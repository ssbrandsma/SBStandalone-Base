#include "account.h"
static int sbt_report_fd = -1;
#include "protocol.h"
#include "lifecycle.h"
#include <pty.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <sys/prctl.h>
#include <signal.h>
#include <poll.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <sys/stat.h>

static volatile sig_atomic_t stopping;
static sbt_failure failure = {SBT_E_UNKNOWN, 0};

static int fail_result(sbt_reason reason, unsigned error, int result)
{
	sbt_fail(&failure, reason, error);
	return result;
}

static void send_denied(int fd)
{
	unsigned char packet[16], detail[8];
	sbt_u32(detail, (uint32_t)failure.reason);
	sbt_u32(detail + 4, failure.error);
	size_t n = sbt_packet(packet, SBT_DENIED, detail, sizeof detail);
	(void)send(fd, packet, n, MSG_DONTWAIT | MSG_NOSIGNAL);
}

static void stop(int sig)
{
	(void)sig;
	stopping = 1;
}

static uint64_t now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

static void group_signal(pid_t pg, int sig)
{
	if (pg > 1 && pg != getpgrp())
		kill(-pg, sig);
}

static void child_fail(int fd, sbt_reason reason, unsigned error, int code)
{
	unsigned char detail[8];
	sbt_u32(detail, (uint32_t)reason);
	sbt_u32(detail + 4, error);
	(void)write(fd, detail, sizeof detail);
	_exit(code);
}

int sbt_session_run(int fd)
{
	if (getuid() != 0 || geteuid() != 0)
		return fail_result(SBT_E_ENV_PRIVILEGE, 0, 77);
	int kind = 0;
	socklen_t kn = sizeof kind;
	struct sockaddr_storage addr;
	socklen_t an = sizeof addr;
	if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &kind, &kn) ||
	    kind != SOCK_SEQPACKET ||
	    getsockname(fd, (struct sockaddr *)&addr, &an) ||
	    addr.ss_family != AF_UNIX)
		return fail_result(SBT_E_ENV_IPC, (unsigned)errno, 78);
	if (!sbt_close_fds2(fd, sbt_report_fd))
		return fail_result(SBT_E_ENV_FDS, (unsigned)errno, 79);
	struct rlimit core = {0, 0};
	if (setrlimit(RLIMIT_CORE, &core))
		return fail_result(SBT_E_ENV_CORE, (unsigned)errno, 79);
	signal(SIGTERM, stop);
	signal(SIGINT, stop);
	signal(SIGHUP, stop);
	signal(SIGPIPE, SIG_IGN);
	pid_t owner = getppid();
	if (prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != owner)
		return fail_result(SBT_E_ENV_PARENT, (unsigned)errno, 80);
#ifdef PR_SET_CHILD_SUBREAPER
	/* Host enhancement only; absence on a legacy kernel is not fatal. */
	(void)prctl(PR_SET_CHILD_SUBREAPER, 1);
#endif
	sbt_account account;
	if (!sbt_authenticate(fd, &account, &failure))
		return 40;
	if (stopping)
		return fail_result(SBT_E_AUTH_CANCELLED, 0, 41);
	int master = -1, slave = -1;
	struct winsize ws = {24, 80, 0, 0};
	if (openpty(&master, &slave, NULL, NULL, &ws))
		return fail_result(SBT_E_PTY_OPEN, (unsigned)errno, 81);
	if (!sbt_nonblock(fd) || !sbt_nonblock(master))
		return fail_result(SBT_E_PTY_NONBLOCK, (unsigned)errno, 81);
	if (fchown(slave, account.uid, account.gid) || fchmod(slave, 0600)) {
		unsigned error = (unsigned)errno;
		close(master);
		close(slave);
		return fail_result(SBT_E_PTY_OWNER, error, 82);
	}
	if (account.uid == 0 && access("/etc/securetty", F_OK) == 0) {
		FILE *f = fopen("/etc/securetty", "r");
		char *tty = ttyname(slave), line[128];
		int ok = 0;
		if (f && tty) {
			while (fgets(line, sizeof line, f)) {
				line[strcspn(line, "\r\n")] = 0;
				if (!strcmp(line, tty + 5))
					ok = 1;
			}
		}
		if (f)
			fclose(f);
		if (!ok) {
			close(master);
			close(slave);
			return fail_result(SBT_E_PTY_SECURETTY, 0, 82);
		}
	}
	/* PTY kernel defaults supply canonical input, echo, ISIG and OPOST. */
	int proof[2];
	if (sbt_pipe(proof, 0)) {
		unsigned error = (unsigned)errno;
		close(master);
		close(slave);
		return fail_result(SBT_E_PTY_PROOF_PIPE, error, 82);
	}
	pid_t child = fork();
	if (child < 0) {
		unsigned error = (unsigned)errno;
		close(master);
		close(slave);
		return fail_result(SBT_E_PTY_FORK, error, 82);
	}
	if (!child) {
		close(proof[0]);
		close(master);
		close(fd);
		signal(SIGTERM, SIG_DFL);
		signal(SIGINT, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		signal(SIGPIPE, SIG_DFL);
		if (setsid() < 0)
			child_fail(proof[1],
				   SBT_E_PTY_SESSION,
				   (unsigned)errno,
				   83);
		if (ioctl(slave, TIOCSCTTY, 0) < 0)
			child_fail(proof[1],
				   SBT_E_PTY_CONTROL,
				   (unsigned)errno,
				   83);
		for (int i = 0; i < 3; i++)
			if (dup2(slave, i) < 0)
				child_fail(proof[1],
					   SBT_E_PTY_STDIO,
					   (unsigned)errno,
					   84);
		if (slave > 2)
			close(slave);
		if (!sbt_close_fds(proof[1]))
			child_fail(
				proof[1], SBT_E_PTY_FDS, (unsigned)errno, 84);
		sbt_enter_account(&account, &failure);
		child_fail(proof[1], failure.reason, failure.error, 85);
	}
	close(proof[1]);
	close(slave);
	struct pollfd pf = {proof[0], POLLIN | POLLHUP, 0};
	int confirmed = poll(&pf, 1, 5000);
	unsigned char detail[8];
	ssize_t evidence =
		confirmed > 0 ? read(proof[0], detail, sizeof detail) : -1;
	unsigned proof_error = confirmed==0 ? 0 : evidence < 0 ? (unsigned)errno : 0;
	close(proof[0]);
	if (evidence != 0) {
		if (evidence == 8)
			sbt_fail(&failure,
				 (sbt_reason)sbt_get32(detail),
				 sbt_get32(detail + 4));
		else
			sbt_fail(&failure,
				 confirmed == 0 ? SBT_E_SHELL_PROOF_TIMEOUT
						: SBT_E_SHELL_PROOF_DATA,
				 proof_error);
		kill(child, SIGKILL);
		waitpid(child, NULL, 0);
		close(master);
		return 85;
	}
	siginfo_t early;
	memset(&early, 0, sizeof early);
	if (waitid(P_PID, (id_t)child, &early, WEXITED | WNOHANG | WNOWAIT) ==
		    0 &&
	    early.si_pid == child && early.si_code != CLD_EXITED) {
		waitpid(child, NULL, 0);
		close(master);
		return fail_result(SBT_E_SHELL_PREEXEC_SIGNAL, 0, 85);
	}
	if (sbt_report_fd >= 0) {
		unsigned char id[4];
		sbt_u32(id, (uint32_t)child);
		(void)write(sbt_report_fd, id, 4);
	}
	unsigned char input[SBT_QUEUE], pending[SBT_DATA + 8],
		packet[SBT_DATA + 8], info[8];
	size_t inlen = 0, outlen = 0;
	pid_t lastgroup = 0;
	int result = 0, exit_status = -1;
	sbt_u32(info, (uint32_t)child);
	outlen = sbt_packet(pending, SBT_READY, info, 4);
	while (!stopping) {
		if (exit_status < 0) {
			siginfo_t evidence;
			memset(&evidence, 0, sizeof evidence);
			if (waitid(P_PID,
				   (id_t)child,
				   &evidence,
				   WEXITED | WNOHANG | WNOWAIT) < 0) {
				result = 86;
				break;
			}
			if (evidence.si_pid == child)
				exit_status =
					evidence.si_code == CLD_EXITED
						? evidence.si_status
						: 128 + evidence.si_status;
		}
		pid_t fg = tcgetpgrp(master);
		if (!outlen && fg > 0 && fg != lastgroup) {
			sbt_u32(info, (uint32_t)fg);
			outlen = sbt_packet(pending, SBT_GROUP, info, 4);
			lastgroup = fg;
		}
		struct pollfd f[2] = {
			{fd,
			 (short)((inlen <= SBT_QUEUE - SBT_DATA ? POLLIN : 0) |
				 (outlen ? POLLOUT : 0)),
			 0},
			{master,
			 (short)((!outlen ? POLLIN : 0) |
				 (inlen ? POLLOUT : 0)),
			 0}};
		int n = poll(f, 2, 20);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			result = 87;
			break;
		}
		if (f[0].revents & (POLLHUP | POLLERR | POLLNVAL))
			break;
		if (f[0].revents & POLLOUT) {
			ssize_t sent = send(fd,
					    pending,
					    outlen,
					    MSG_DONTWAIT | MSG_NOSIGNAL);
			if (sent == (ssize_t)outlen)
				outlen = 0;
			else if (sent >= 0 ||
				 (errno != EAGAIN && errno != EWOULDBLOCK &&
				  errno != EINTR)) {
				result = 88;
				break;
			}
		}
		if (f[0].revents & POLLIN) {
			ssize_t got = sbt_recv(fd, packet, sizeof packet);
			unsigned type;
			size_t length;
			if (!got)
				break;
			if (got < 0) {
				if (got == -2 ||
				    (errno != EAGAIN && errno != EINTR)) {
					result = 89;
					break;
				}
			} else if (!sbt_parse(packet,
					      (size_t)got,
					      &type,
					      &length)) {
				result = 90;
				break;
			} else if (type == SBT_INPUT && length &&
				   length <= SBT_QUEUE - inlen) {
				memcpy(input + inlen, packet + 8, length);
				inlen += length;
			} else if (type == SBT_RESIZE && length == 4) {
				ws.ws_row =
					(unsigned short)(((unsigned)packet[8]
							  << 8) |
							 packet[9]);
				ws.ws_col =
					(unsigned short)(((unsigned)packet[10]
							  << 8) |
							 packet[11]);
				if (ws.ws_row < 2 || ws.ws_col < 2 ||
				    ws.ws_row > 300 || ws.ws_col > 500 ||
				    ioctl(master, TIOCSWINSZ, &ws)) {
					result = 91;
					break;
				}
			} else if (type == SBT_CLOSE && !length)
				break;
			else {
				result = 92;
				break;
			}
		}
		if (inlen && (f[1].revents & POLLOUT)) {
			ssize_t wrote = write(master, input, inlen);
			if (wrote > 0) {
				memmove(input,
					input + wrote,
					inlen - (size_t)wrote);
				inlen -= (size_t)wrote;
			} else if (wrote < 0 && errno != EAGAIN &&
				   errno != EINTR) {
				result = 93;
				break;
			}
		}
		if (!outlen && (f[1].revents & (POLLIN | POLLHUP))) {
			unsigned char data[SBT_DATA];
			ssize_t got = read(master, data, sizeof data);
			if (got > 0)
				outlen = sbt_packet(
					pending, SBT_OUTPUT, data, (size_t)got);
			else if (!got || (got < 0 && errno == EIO))
				break;
			else if (errno != EAGAIN && errno != EINTR) {
				result = 94;
				break;
			}
		}
	}
	if (exit_status < 0 && !stopping) {
		uint64_t until = now_ms() + 100;
		while (now_ms() < until) {
			siginfo_t end;
			memset(&end, 0, sizeof end);
			if (waitid(P_PID,
				   (id_t)child,
				   &end,
				   WEXITED | WNOHANG | WNOWAIT) < 0)
				break;
			if (end.si_pid == child) {
				exit_status = end.si_code == CLD_EXITED
						      ? end.si_status
						      : 128 + end.si_status;
				break;
			}
			poll(NULL, 0, 5);
		}
	}

	if (exit_status >= 0) {
		unsigned char status_bytes[4], exit_packet[12];
		sbt_u32(status_bytes, (uint32_t)exit_status);
		size_t n = sbt_packet(exit_packet, SBT_EXIT, status_bytes, 4);
		(void)send(fd, exit_packet, n, MSG_DONTWAIT | MSG_NOSIGNAL);
	}
	/* Own only these terminal process groups; never kill arbitrary PIDs. */
	pid_t fg = tcgetpgrp(master);
	group_signal(fg, SIGHUP);
	group_signal(child, SIGHUP);
	sbt_signal_session(child, SIGTERM);
	group_signal(fg, SIGTERM);
	group_signal(child, SIGTERM);
	close(master);
	close(fd);
	uint64_t deadline = now_ms() + 250;
	int status;
	while (now_ms() < deadline) {
		poll(NULL, 0, 10);
	}
	group_signal(fg, SIGKILL);
	group_signal(child, SIGKILL);
	sbt_signal_session(child, SIGKILL);
	deadline = now_ms() + 1000;
	while (now_ms() < deadline) {
		pid_t p = waitpid(-1, &status, WNOHANG);
		if (p < 0 && errno == ECHILD)
			break;
		if (!p)
			poll(NULL, 0, 10);
	}
	memset(input, 0, sizeof input);
	return result;
}

/* A per-session guardian owns only this helper tree. It never reaps webserver
 * firmware/image/music workers. Legacy kernels may lack subreaping; normal
 * children remain explicitly waited, orphan fallback belongs to system init. */
int main(int argc, char **argv)
{
	if (argc != 3 || strcmp(argv[1], "--ipc-fd") || strcmp(argv[2], "3") ||
	    getuid() != 0 || geteuid() != 0)
		return 77;
	struct rlimit core = {0, 0};
	if (setrlimit(RLIMIT_CORE, &core))
		return 77;
	if (!sbt_close_fds(3))
		return 78;
#ifdef SB_TERMINAL_TESTING
	const char *test_root = getenv("SB_TERMINAL_TEST_ROOT");
	if (!test_root || chroot(test_root) || chdir("/"))
		return 78;
#endif
	signal(SIGTERM, stop);
	signal(SIGINT, stop);
	signal(SIGHUP, stop);
	signal(SIGPIPE, SIG_IGN);
	pid_t parent = getppid();
	if (prctl(PR_SET_PDEATHSIG, SIGTERM) || getppid() != parent)
		return 79;
#ifdef PR_SET_CHILD_SUBREAPER
	(void)prctl(PR_SET_CHILD_SUBREAPER, 1);
#endif
	int report[2];
	if (sbt_pipe(report, 1)) {
		fail_result(SBT_E_ENV_PIPE, (unsigned)errno, 80);
		send_denied(3);
		return 80;
	}
	pid_t worker = fork();
	if (worker < 0) {
		fail_result(SBT_E_ENV_FORK, (unsigned)errno, 80);
		send_denied(3);
		return 80;
	}
	if (!worker) {
		close(report[0]);
		sbt_report_fd = report[1];
		int result = sbt_session_run(3);
		if (result) {
			send_denied(3);
		}
		return result;
	}
	close(3);
	close(report[1]);
	pid_t session = 0;
	int status = 0;
	for (;;) {
		unsigned char info[4];
		ssize_t n = read(report[0], info, 4);
		if (n == 4)
			session = (pid_t)sbt_get32(info);
		pid_t done = waitpid(worker, &status, WNOHANG);
		if (done == worker)
			break;
		if (done < 0 && errno != EINTR)
			break;
		if (stopping) {
			kill(worker, SIGTERM);
			uint64_t until = now_ms() + 500;
			while (now_ms() < until &&
			       waitpid(worker, &status, WNOHANG) == 0)
				poll(NULL, 0, 10);
			if (waitpid(worker, &status, WNOHANG) == 0) {
				kill(worker, SIGKILL);
				waitpid(worker, &status, 0);
			}
			break;
		}
		poll(NULL, 0, 20);
	}
	close(report[0]);
	if (!WIFEXITED(status)) {
		sbt_signal_session(session, SIGTERM);
		poll(NULL, 0, 100);
		sbt_signal_session(session, SIGKILL);
	}
	uint64_t until = now_ms() + 1000;
	while (now_ms() < until) {
		pid_t p = waitpid(-1, NULL, WNOHANG);
		if (p < 0 && errno == ECHILD)
			break;
		if (!p)
			poll(NULL, 0, 10);
	}
	return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
