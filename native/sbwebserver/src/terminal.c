#include "../../sbterminal/protocol.h"
#include "../../sbterminal/policy.h"
#include "../../sbterminal/lifecycle.h"
#include "mongoose.h"
#include "terminal.h"
#include "auth.h"
#include "settings.h"
#include "portal.h"
#include "backup.h"
#include "firmware.h"
#include <ifaddrs.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <sys/prctl.h>
#include <stdlib.h>
#include <stdio.h>
#include <limits.h>
#include <time.h>
#include <syslog.h>

#define WS_MESSAGE 8192u
#define WS_HIGH 65536u

typedef struct {
	pthread_mutex_t lock;
	pthread_cond_t wake;
	pthread_t thread;
	int requested, finished, stop, published, exit_status;
	pid_t pid, shell, fg;
	char executable[PATH_MAX];
	long maxfd;
#ifdef SB_TERMINAL_TESTING
	char test_root[PATH_MAX + 40], test_failure[100];
#endif
} Launcher;

static Launcher worker = {.lock = PTHREAD_MUTEX_INITIALIZER,
			  .wake = PTHREAD_COND_INITIALIZER};

typedef struct {
	struct mg_connection *c;
	int active, fd, closing, started, ready, root_allowed, remote_allowed,
		diagnosed, idle;
	unsigned long serial;
	unsigned char peer[16];
	int peer6;
	unsigned char queued[SBT_QUEUE];
	size_t qlen;
	uint64_t since, last, blocked, input_blocked, ping, pong, closed_at,
		next_policy;
	mg_event_handler_t ws_parser;
	size_t send_peak, recv_peak, input_peak;
} Terminal;

static Terminal *current;
static int shutting_down;
#define S (*current)
static char webroot[PATH_MAX];

static struct {
	char value[65];
	unsigned long serial;
	unsigned char peer[16];
	int peer6;
	uint64_t until;
} attach;

static struct {
	unsigned attempts, failed;
	uint64_t window, cooldown;
} limits;

static void erase(void *p, size_t n)
{
	volatile unsigned char *v = p;
	while (n--)
		*v++ = 0;
}

static int eq(struct mg_str s, const char *p)
{
	return s.len == strlen(p) && !memcmp(s.buf, p, s.len);
}

static void terminal_diagnostic(unsigned reason, unsigned error)
{
	const char *name = sbt_reason_name(reason),
		   *stage = sbt_reason_stage(reason);
	syslog(LOG_AUTHPRIV | LOG_NOTICE,
	       "{\"event\":\"terminal_failure\",\"stage\":\"%s\",\"reason\":\"%"
	       "s\",\"errno\":%u}",
	       stage,
	       name,
	       error);
#ifdef SB_TERMINAL_TESTING
	fprintf(stderr,
		"{\"event\":\"terminal_failure\",\"stage\":\"%s\",\"reason\":"
		"\"%s\",\"errno\":%u}\n",
		stage,
		name,
		error);
#endif
}

static void signal_group(pid_t pg, int sig)
{
	if (pg > 1 && pg != getpgrp())
		kill(-pg, sig);
}

/* This thread exclusively owns blocking spawn/wait/cleanup operations. */
static void *launch_thread(void *unused)
{
	(void)unused;
	{
		pthread_mutex_lock(&worker.lock);
		worker.requested = 0;
		worker.finished = 0;
		worker.shell = worker.fg = 0;
		pthread_mutex_unlock(&worker.lock);
		int pair[2] = {-1, -1};
		pid_t pid = -1;
		int launch_error = 0;
		if (!sbt_socketpair(pair)) {
			int cap = 16384;
			setsockopt(pair[0],
				   SOL_SOCKET,
				   SO_SNDBUF,
				   &cap,
				   sizeof cap);
			setsockopt(pair[1],
				   SOL_SOCKET,
				   SO_SNDBUF,
				   &cap,
				   sizeof cap);
			sbt_nonblock(pair[0]);
			pid = fork();
			if (pid < 0)
				launch_error = SBT_E_TRANSPORT_FORK;
			if (!pid) {
				/* No allocator, login or PTY operations after
				 * multithreaded fork. */
				if (dup2(pair[1], 3) < 0)
					_exit(100);
				if (fcntl(3, F_SETFD, 0) < 0)
					_exit(101);
				for (int fd = 4; fd < worker.maxfd; fd++)
					close(fd);
				char *args[] = {worker.executable,
						"--ipc-fd",
						"3",
						NULL};
				char *env[] = {"PATH=/usr/bin:/bin",
#ifdef SB_TERMINAL_TESTING
					       worker.test_root,
					       worker.test_failure,
#endif
					       NULL};
				execve(args[0], args, env);
				_exit(102);
			}
			close(pair[1]);
			pair[1] = -1;
		} else
			launch_error = SBT_E_TRANSPORT_SOCKET;
		pthread_mutex_lock(&worker.lock);
		worker.pid = pid;
		worker.published = pid > 0 ? pair[0] : -1;
		if (pid < 0 && pair[0] >= 0)
			close(pair[0]);
		pthread_mutex_unlock(&worker.lock);
		int status = 0;
		if (pid > 0) {
			while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
			}
		}
		/* Only signal the recorded terminal session if the guardian
		 * dies; never reap another web module's child process. */
		pthread_mutex_lock(&worker.lock);
		pid_t shell = worker.shell, fg = worker.fg;
		pthread_mutex_unlock(&worker.lock);
		if (pid > 0 && !WIFEXITED(status)) {
			sbt_signal_session(shell, SIGTERM);
			signal_group(fg, SIGTERM);
			signal_group(shell, SIGTERM);
			struct timespec pause = {0, 100000000};
			nanosleep(&pause, NULL);
			signal_group(fg, SIGKILL);
			signal_group(shell, SIGKILL);
			sbt_signal_session(shell, SIGKILL);
		}
		pthread_mutex_lock(&worker.lock);
		worker.pid = 0;
		worker.shell = worker.fg = 0;
		worker.finished = 1;
		worker.exit_status =
			launch_error
				? -launch_error
				: (WIFEXITED(status) ? WEXITSTATUS(status)
						     : 128 + WTERMSIG(status));
		pthread_mutex_unlock(&worker.lock);
		return NULL;
	}
}

static void begin_close(void)
{
	if (!current)
		return;
	if (!S.closing)
		S.closed_at = mg_millis();
	S.closing = 1;
	erase(S.queued, sizeof S.queued);
	S.qlen = 0;
	if (S.fd >= 0) {
		close(S.fd);
		S.fd = -1;
	}
	if (S.c) {
		if (!S.c->is_closing && !S.c->is_draining) {
			mg_ws_send(S.c,
				   "{\"state\":\"disconnected\"}",
				   sizeof "{\"state\":\"disconnected\"}" - 1,
				   WEBSOCKET_OP_TEXT);
			unsigned char close_code[2] = {3, 232};
			mg_ws_send(S.c, close_code, 2, WEBSOCKET_OP_CLOSE);
		}
		S.c->is_draining = 1;
	}
}

/* Exactly one occurrence: duplicate security headers fail closed. */
static const struct mg_str *header(struct mg_http_message *m, const char *name)
{
	const struct mg_str *result = NULL;
	for (size_t i = 0; i < sizeof m->headers / sizeof m->headers[0]; i++) {
		if (!m->headers[i].name.len)
			break;
		if (!mg_strcasecmp(m->headers[i].name, mg_str(name))) {
			if (result)
				return NULL;
			result = &m->headers[i].value;
		}
	}
	return result;
}

static int
required(struct mg_http_message *m, const char *name, const char *value)
{
	const struct mg_str *p = header(m, name);
	return p && eq(*p, value);
}

static void protocol_failure(struct mg_connection *c)
{
	c->is_closing = 1;
	if (c == S.c)
		begin_close();
}

/* Guard the vendored decoder BEFORE it unmasks/reassembles any frame.
 * SBT deliberately rejects fragmentation/extensions and all unknown opcodes. */
static void guarded_ws(struct mg_connection *c, int ev, void *data)
{
	if (ev == MG_EV_READ) {
		if (c->recv.len > 12288) {
			protocol_failure(c);
			return;
		}
		size_t off = 0;
		while (c->recv.len - off >= 2) {
			unsigned char *p = c->recv.buf + off;
			size_t n = p[1] & 127u, h = 2;
			unsigned op = p[0] & 15u;
			if ((p[0] & 0xf0u) != 0x80u || !(p[1] & 128u) ||
			    !(op == 1 || op == 2 || op == 8 || op == 9 ||
			      op == 10)) {
				protocol_failure(c);
				return;
			}
			if (n == 127) {
				protocol_failure(c);
				return;
			}
			if (n == 126) {
				if (c->recv.len - off < 4)
					break;
				n = ((size_t)p[2] << 8) | p[3];
				h = 4;
				if (n < 126) {
					protocol_failure(c);
					return;
				}
			}
			if (n > WS_MESSAGE ||
			    (op >= 8 && (n > 125 || (n == 1 && op == 8)))) {
				protocol_failure(c);
				return;
			}
			h += 4;
			if (c->recv.len - off < h + n)
				break;
			off += h + n;
		}
	}
	if (!c->is_closing && S.ws_parser)
		S.ws_parser(c, ev, data);
}

static int enqueue(unsigned type, const void *p, size_t n)
{
	if (n > SBT_DATA || S.qlen + 8 + n > sizeof S.queued)
		return 0;
	S.qlen += sbt_packet(S.queued + S.qlen, type, p, n);
	if (S.qlen > S.input_peak)
		S.input_peak = S.qlen;
	return 1;
}

static void response(struct mg_connection *c, int code, const char *message)
{
	mg_http_reply(
		c,
		code,
		"Content-Type: application/json\r\nCache-Control: no-store\r\n",
		"{\"error\":%m}",
		MG_ESC(message));
}

static int unique_headers(struct mg_http_message *m)
{
	for (size_t i = 0; i < sizeof m->headers / sizeof m->headers[0] &&
			   m->headers[i].name.len;
	     i++)
		for (size_t j = 0; j < i; j++)
			if (!mg_strcasecmp(m->headers[i].name,
					   m->headers[j].name))
				return 0;
	return 1;
}

static int strict_origin(struct mg_connection *c, struct mg_http_message *m)
{
	const struct mg_str *o = header(m, "Origin"), *h = header(m, "Host");
	if (!o || !h)
		return 0;
	for (size_t i = 0; i < h->len; i++)
		if ((unsigned char)h->buf[i] < 33 ||
		    (unsigned char)h->buf[i] > 126)
			return 0;
	return c->is_tls && o && h && o->len == 8 + h->len &&
	       !memcmp(o->buf, "https://", 8) &&
	       !memcmp(o->buf + 8, h->buf, h->len) && portal_host_ok(c, m);
}

static int local_network(struct mg_connection *c)
{
	if (c->rem.is_ip6)
		return 0;
	if (c->rem.ip[0] == 127 && c->loc.ip[0] == 127)
		return 1;
	struct ifaddrs *all = NULL;
	int allowed = 0;
	if (getifaddrs(&all))
		return 0;
	for (struct ifaddrs *a = all; a; a = a->ifa_next) {
		if (!a->ifa_addr || !a->ifa_netmask ||
		    a->ifa_addr->sa_family != AF_INET ||
		    !(a->ifa_flags & IFF_UP))
			continue;
		const char *name = a->ifa_name;
		if (strncmp(name, "eth", 3) && strncmp(name, "wlan", 4) &&
		    strncmp(name, "en", 2) && strncmp(name, "wl", 2))
			continue;
		const unsigned char *ip =
			(const unsigned char *)&(
				(struct sockaddr_in *)a->ifa_addr)
				->sin_addr;
		const unsigned char *mask =
			(const unsigned char *)&(
				(struct sockaddr_in *)a->ifa_netmask)
				->sin_addr;
		if (memcmp(c->loc.ip, ip, 4))
			continue;
		int match = 1;
		for (int i = 0; i < 4; i++)
			if ((c->rem.ip[i] & mask[i]) != (ip[i] & mask[i]))
				match = 0;
		if (match)
			allowed = 1;
	}
	freeifaddrs(all);
	return allowed;
}

static int helper_path(char *path, size_t capacity)
{
#ifdef SB_TERMINAL_TESTING
	const char *override = getenv("SB_TERMINAL_TEST_HELPER");
	if (override) {
		if (strlen(override) >= capacity)
			return 0;
		strcpy(path, override);
	} else
#endif
	{
		ssize_t n = readlink("/proc/self/exe", path, capacity - 1);
		if (n <= 0)
			return 0;
		path[n] = 0;
		char *slash = strrchr(path, '/');
		if (!slash)
			return 0;
		*slash = 0;
		if (strlen(path) + 20 >= capacity)
			return 0;
		strcat(path, "/sb-terminal-helper");
	}
	struct stat st;
	int trusted = !lstat(path, &st) && S_ISREG(st.st_mode) &&
		      st.st_uid == 0 && !(st.st_mode & 0022) &&
		      !(st.st_mode & (S_ISUID | S_ISGID)) &&
		      access(path, X_OK) == 0;
#ifdef SB_TERMINAL_TESTING
	if (override)
		return trusted; /* isolated host helper intentionally resides in
				   /tmp */
#endif
	return trusted && sbt_trusted(path, 0);
}

static int platform_ok(void)
{
	char helper[PATH_MAX];
	if (getuid() != 0 || geteuid() != 0 ||
	    !helper_path(helper, sizeof helper))
		return 0;
#ifdef SB_TERMINAL_TESTING
	if (getenv("SB_TERMINAL_TEST_ROOT"))
		return 1;
#endif
	return sbt_platform_policy();
}

static int maintenance(const Settings *s)
{
	return s->readonly || backup_busy() || firmware_terminal_locked();
}

static void config_reply(struct mg_connection *c, const Settings *s)
{
	mg_http_reply(
		c,
		200,
		"Content-Type: application/json\r\nCache-Control: no-store\r\n",
		"{\"enabled\":%s,\"allow_root\":%s,\"allow_remote\":%s,\"idle_"
		"seconds\":%d,\"max_seconds\":1800,\"available\":%s,\"busy\":%"
		"s,\"maintenance\":%s,\"exposure\":%m}",
		s->web_terminal_enabled ? "true" : "false",
		s->web_terminal_allow_root ? "true" : "false",
		s->web_terminal_allow_remote ? "true" : "false",
		s->web_terminal_idle_seconds,
		platform_ok() ? "true" : "false",
		(current || attach.until > mg_millis()) ? "true" : "false",
		maintenance(s) ? "true" : "false",
		MG_ESC(s->web_terminal_allow_remote
			       ? "all HTTPS management interfaces"
			       : "direct Ethernet/Wi-Fi subnets and HTTPS "
				 "loopback"));
}

static int rate_ok(int failed)
{
	uint64_t now = mg_millis();
	if (now - limits.window > 60000) {
		limits.window = now;
		limits.attempts = limits.failed = 0;
	}
	if (failed) {
		limits.failed++;
		if (limits.failed >= 5)
			limits.cooldown = now + 60000;
		return 0;
	}
	if (now < limits.cooldown || limits.attempts >= 30)
		return 0;
	return 1;
}

static int make_nonce(void)
{
	unsigned char raw[32];
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;
	size_t n = 0;
	while (n < sizeof raw) {
		ssize_t got = read(fd, raw + n, sizeof raw - n);
		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			break;
		n += (size_t)got;
	}
	close(fd);
	if (n != sizeof raw)
		return 0;
	for (size_t i = 0; i < sizeof raw; i++)
		snprintf(attach.value + 2 * i, 3, "%02x", raw[i]);
	erase(raw, sizeof raw);
	return 1;
}

static int nonce_matches(struct mg_connection *c,
			 struct mg_http_message *m,
			 unsigned long serial)
{
	const struct mg_str *p = header(m, "Sec-WebSocket-Protocol");
	const char prefix[] = "sb-terminal-v1, nonce.";
	if (!p || p->len != sizeof prefix - 1 + 64 ||
	    memcmp(p->buf, prefix, sizeof prefix - 1) ||
	    attach.until <= mg_millis() || attach.serial != serial ||
	    attach.peer6 != c->rem.is_ip6 || memcmp(attach.peer, c->rem.ip, 16))
		return 0;
	unsigned diff = 0;
	for (int i = 0; i < 64; i++)
		diff |= (unsigned char)(attach.value[i] ^
					p->buf[sizeof prefix - 1 + i]);
	return !diff;
}

static int
start_worker(struct mg_connection *c, const Settings *s, unsigned long serial)
{
	current = calloc(1, sizeof *current);
	if (!current)
		return 0;
	S.c = c;
	S.active = 1;
	S.fd = -1;
	S.serial = serial;
	S.root_allowed = s->web_terminal_allow_root;
	S.remote_allowed = s->web_terminal_allow_remote;
	S.idle = s->web_terminal_idle_seconds;
	S.since = S.last = S.pong = mg_millis();
	memcpy(S.peer, c->rem.ip, 16);
	S.peer6 = c->rem.is_ip6;
	if (!helper_path(worker.executable, sizeof worker.executable)) {
		free(current);
		current = NULL;
		return 0;
	}
	worker.maxfd = sysconf(_SC_OPEN_MAX);
	if (worker.maxfd < 0 || worker.maxfd > INT_MAX) {
		free(current);
		current = NULL;
		return 0;
	}
	worker.finished = 0;
	worker.published = -1;
	worker.pid = worker.shell = worker.fg = 0;
#ifdef SB_TERMINAL_TESTING
	snprintf(worker.test_root,
		 sizeof worker.test_root,
		 "SB_TERMINAL_TEST_ROOT=%s",
		 getenv("SB_TERMINAL_TEST_ROOT")
			 ? getenv("SB_TERMINAL_TEST_ROOT")
			 : "");
	snprintf(worker.test_failure,
		 sizeof worker.test_failure,
		 "SB_TERMINAL_TEST_TRANSITION_FAIL=%s",
		 getenv("SB_TERMINAL_TEST_TRANSITION_FAIL")
			 ? getenv("SB_TERMINAL_TEST_TRANSITION_FAIL")
			 : "");
#endif
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&attr, 128 * 1024);
	int status = pthread_create(&worker.thread, &attr, launch_thread, NULL);
	pthread_attr_destroy(&attr);
	if (status) {
		free(current);
		current = NULL;
		return 0;
	}
	return 1;
}

static void ws_message(struct mg_connection *c, struct mg_ws_message *m)
{
	if (!current || c != S.c || S.closing)
		return;
	S.last = mg_millis();
	unsigned op = m->flags & 15;
	if (!S.started) {
		if (op != 1 || m->data.len > 768 ||
		    memmem(m->data.buf, m->data.len, "\\u0000", 6)) {
			erase((void *)m->data.buf, m->data.len);
			protocol_failure(c);
			return;
		}
		char *type = mg_json_get_str(m->data, "$.type"),
		     *name = mg_json_get_str(m->data, "$.username"),
		     *password = mg_json_get_str(m->data, "$.password");
		int valid = type && !strcmp(type, "auth") && name && password &&
			    strlen(name) > 0 && strlen(name) <= 64 &&
			    strlen(password) > 0 && strlen(password) <= 512;
		if (valid) {
			unsigned char auth[580];
			size_t n = strlen(name), p = strlen(password);
			auth[0] = (unsigned char)S.root_allowed;
			memcpy(auth + 1, name, n + 1);
			memcpy(auth + 2 + n, password, p + 1);
			valid = enqueue(SBT_AUTH, auth, n + p + 3);
			erase(auth, sizeof auth);
		}
		if (password) {
			erase(password, strlen(password));
			free(password);
		}
		if (name)
			free(name);
		if (type)
			free(type);
		erase((void *)m->data.buf, m->data.len);
		if (!valid) {
			rate_ok(1);
			protocol_failure(c);
			return;
		}
		S.started = 1;
		return;
	}
	if (op == 1 && eq(m->data, "close")) {
		begin_close();
		return;
	}
	if (!S.ready) {
		protocol_failure(c);
		return;
	}
	if (op == 2 && m->data.len && m->data.len <= WS_MESSAGE) {
		for (size_t off = 0; off < m->data.len;) {
			size_t n = m->data.len - off;
			if (n > SBT_DATA)
				n = SBT_DATA;
			if (!enqueue(SBT_INPUT, m->data.buf + off, n)) {
				protocol_failure(c);
				return;
			}
			off += n;
		}
	} else if (op == 1 && m->data.len == 7 && m->data.buf[0] == 'R') {
		const unsigned char *p = (const unsigned char *)m->data.buf;
		unsigned rows = 0, cols = 0;
		unsigned char resize[4];
		for (unsigned i = 1; i < 7; i++) {
			if (p[i] < '0' || p[i] > '9') {
				protocol_failure(c);
				return;
			}
			if (i < 4)
				rows = rows * 10 + p[i] - '0';
			else
				cols = cols * 10 + p[i] - '0';
		}
		resize[0] = (unsigned char)(rows >> 8);
		resize[1] = (unsigned char)rows;
		resize[2] = (unsigned char)(cols >> 8);
		resize[3] = (unsigned char)cols;
		if (rows < 2 || rows > 300 || cols < 2 || cols > 500 ||
		    !enqueue(SBT_RESIZE, resize, 4))
			protocol_failure(c);
	} else
		protocol_failure(c);
	if (S.qlen >= 8192)
		c->is_full = 1;
}

static const char *static_asset(const char *base)
{
	if (!strcmp(base, "terminal") || !strcmp(base, "terminal.html"))
		return "terminal.html";
	const char *names[] = {"terminal.js",
			       "terminal.css",
			       "terminal-xterm.js",
			       "terminal-xterm.css",
			       "terminal-fit.js",
			       NULL};
	for (int i = 0; names[i]; i++)
		if (!strcmp(base, names[i]))
			return names[i];
	return NULL;
}

int terminal_event(struct mg_connection *c, int ev, void *data)
{
	if (current && c == S.c) {
		if (ev == MG_EV_WS_MSG) {
			ws_message(c, data);
			return 1;
		}
		if (ev == MG_EV_WS_CTL) {
			struct mg_ws_message *m = data;
			if ((m->flags & 15) == 10)
				S.pong = mg_millis();
			return 1;
		}
		if (ev == MG_EV_CLOSE) {
			if (!S.closing && !S.ready && !S.diagnosed) {
				terminal_diagnostic(SBT_E_AUTH_CANCELLED, 0);
				S.diagnosed = 1;
			}
			S.c = NULL;
			begin_close();
			return 1;
		}
		if (ev == MG_EV_POLL) {
			if (c->recv.len > S.recv_peak)
				S.recv_peak = c->recv.len;
			return 1;
		}
	}
	if (ev != MG_EV_HTTP_HDRS && ev != MG_EV_HTTP_MSG)
		return 0;
	struct mg_http_message *m = data;
	char path[256];
	int decoded =
		mg_url_decode(m->uri.buf, m->uri.len, path, sizeof path, 0);
	if (decoded < 0)
		return 0;
	path[decoded] = 0;
	const char *base = strrchr(path, '/');
	base = base ? base + 1 : path;
	const char *asset = static_asset(base);
	int api = !strncmp(path, "/api/terminal", 13);
	if (!api && !asset)
		return 0;
	if (!c->is_tls) {
		response(c, 426, "Terminal requires the HTTPS portal");
		c->is_draining = 1;
		return 1;
	}
	if (!unique_headers(m) || !portal_host_ok(c, m) || m->query.len ||
	    m->head.len > 4096 || m->body.len > 1024 ||
	    header(m, "Transfer-Encoding")) {
		response(c, 400, "Invalid terminal request");
		c->is_draining = 1;
		return 1;
	}
	if (ev == MG_EV_HTTP_HDRS) {
		if (eq(m->uri, "/api/terminal/ws") && m->body.len) {
			response(c, 400, "Upgrade body forbidden");
			c->is_draining = 1;
		}
		return 1;
	}
	if (c->is_draining)
		return 1;
	if (shutting_down) {
		response(c, 503, "Terminal is shutting down");
		return 1;
	}
	if (asset) {
		char expected[100];
		snprintf(expected, sizeof expected, "/%s", asset);
		if ((strcmp(path, expected) && strcmp(path, "/terminal")) ||
		    !eq(m->method, "GET")) {
			response(c, 404, "Not found");
			return 1;
		}
		char file[PATH_MAX + 64];
		snprintf(file, sizeof file, "%s/%s", webroot, asset);
		struct mg_http_serve_opts opts = {0};
		opts.extra_headers =
			"Cache-Control: no-store\r\nX-Content-Type-Options: "
			"nosniff\r\nX-Frame-Options: "
			"DENY\r\nContent-Security-Policy: default-src 'self'; "
			"script-src 'self'; style-src 'self' 'unsafe-inline'; "
			"connect-src 'self'; object-src 'none'; "
			"frame-ancestors 'none'; base-uri 'none'; form-action "
			"'self'\r\n";
		mg_http_serve_file(c, m, file, &opts);
		return 1;
	}
	unsigned long serial = auth_secure_serial(c, m);
	if (!serial) {
		response(c,
			 401,
			 "Pair this browser through the HTTPS portal first");
		return 1;
	}
	Settings settings;
	settings_load(&settings);
	if (!settings.web_terminal_allow_remote && !local_network(c)) {
		response(c, 403, "Terminal remote access is disabled");
		return 1;
	}
	if (eq(m->uri, "/api/terminal/config") && eq(m->method, "GET")) {
		config_reply(c, &settings);
		return 1;
	}
	if (!strict_origin(c, m)) {
		response(c, 403, "Same-origin HTTPS required");
		return 1;
	}
	if (eq(m->uri, "/api/terminal/config") && eq(m->method, "PUT")) {
		if (maintenance(&settings)) {
			response(c,
				 423,
				 "Management is read-only or maintenance is "
				 "active");
			return 1;
		}
		bool value;
		double idle;
		if (mg_json_get_bool(m->body, "$.enabled", &value))
			settings.web_terminal_enabled = value;
		if (mg_json_get_bool(m->body, "$.allow_root", &value))
			settings.web_terminal_allow_root = value;
		if (mg_json_get_bool(m->body, "$.allow_remote", &value))
			settings.web_terminal_allow_remote = value;
		if (mg_json_get_num(m->body, "$.idle_seconds", &idle)) {
			if (idle < 30 || idle > 900 || idle != (int)idle) {
				response(c,
					 400,
					 "Idle timeout must be 30–900 seconds");
				return 1;
			}
			settings.web_terminal_idle_seconds = (int)idle;
		}
		if (settings.web_terminal_enabled && !platform_ok()) {
			response(c,
				 503,
				 "Terminal helper or supported local SqueezeOS "
				 "authentication policy unavailable");
			return 1;
		}
		if (settings_save(&settings)) {
			response(c, 500, "Could not save terminal policy");
			return 1;
		}
		erase(&attach, sizeof attach);
		if (current)
			begin_close();
		config_reply(c, &settings);
		return 1;
	}
	if (!settings.web_terminal_enabled) {
		response(c, 403, "Terminal disabled");
		return 1;
	}
	if (maintenance(&settings)) {
		response(c, 423, "Maintenance is active");
		return 1;
	}
	if (!platform_ok()) {
		response(c, 503, "Terminal authentication policy unsupported");
		return 1;
	}
	if (eq(m->uri, "/api/terminal/attach") && eq(m->method, "POST")) {
		if (current || attach.until > mg_millis()) {
			response(c,
				 409,
				 "A terminal is already pending or active");
			return 1;
		}
		if (!rate_ok(0)) {
			response(c,
				 429,
				 "Terminal login cooldown; try again later");
			return 1;
		}
		limits.attempts++;
		if (!make_nonce()) {
			response(c, 503, "Secure random source unavailable");
			return 1;
		}
		attach.serial = serial;
		memcpy(attach.peer, c->rem.ip, 16);
		attach.peer6 = c->rem.is_ip6;
		attach.until = mg_millis() + 5000;
		mg_http_reply(c,
			      200,
			      "Content-Type: "
			      "application/json\r\nCache-Control: no-store\r\n",
			      "{\"nonce\":\"%s\",\"expires_ms\":5000}",
			      attach.value);
		return 1;
	}
	if (eq(m->uri, "/api/terminal/ws")) {
		const struct mg_str *key = header(m, "Sec-WebSocket-Key"),
				    *extension = header(
					    m, "Sec-WebSocket-Extensions");
		char decoded_key[20];
		if (!eq(m->method, "GET") || !eq(m->proto, "HTTP/1.1") ||
		    m->body.len || !required(m, "Upgrade", "websocket") ||
		    !required(m, "Connection", "Upgrade") ||
		    !required(m, "Sec-WebSocket-Version", "13") || !key ||
		    key->len != 24 || key->buf[22] != '=' ||
		    key->buf[23] != '=' ||
		    mg_base64_decode(key->buf,
				     key->len,
				     decoded_key,
				     sizeof decoded_key) != 16 ||
		    (extension &&
		     !eq(*extension,
			 "permessage-deflate; client_max_window_bits"))) {
			response(c, 400, "Malformed WebSocket upgrade");
			return 1;
		}
		if (current) {
			response(c, 409, "A terminal is already active");
			return 1;
		}
		if (!nonce_matches(c, m, serial)) {
			response(c,
				 403,
				 "Expired, replayed or invalid terminal "
				 "attachment");
			return 1;
		}
		erase(&attach, sizeof attach);
		if (!rate_ok(0) || !start_worker(c, &settings, serial)) {
			response(c, 503, "Terminal currently unavailable");
			return 1;
		}
		/* Mongoose must echo one selected protocol, never the nonce
		 * list. */
		for (size_t i = 0; i < sizeof m->headers / sizeof m->headers[0];
		     i++)
			if (eq(m->headers[i].name, "Sec-WebSocket-Protocol") ||
			    !mg_strcasecmp(m->headers[i].name,
					   mg_str("Sec-WebSocket-Protocol")))
				m->headers[i].value = mg_str("sb-terminal-v1");
		mg_ws_upgrade(c, m, "");
		S.ws_parser = c->pfn;
		c->pfn = guarded_ws;
		c->recv.align = 1024;
		c->is_hexdumping = 0;
		return 1;
	}
	response(c, 404, "Terminal endpoint not found");
	return 1;
}

void terminal_init(const char *root)
{
	shutting_down = 0;
	snprintf(webroot, sizeof webroot, "%s", root ? root : "web");
}

int terminal_active(void)
{
	return current != NULL;
}

void terminal_tick(void)
{
	uint64_t now = mg_millis();
	if (attach.until && attach.until <= now)
		erase(&attach, sizeof attach);
	if (!current)
		return;
	int finished;
	pthread_mutex_lock(&worker.lock);
	if (worker.published >= 0) {
		int fd = worker.published;
		worker.published = -1;
		if (S.closing)
			close(fd);
		else
			S.fd = fd;
	}
	finished = worker.finished;
	pthread_mutex_unlock(&worker.lock);
	if (now >= S.next_policy) {
		Settings s;
		settings_load(&s);
		S.next_policy = now + 250;
		if (!s.web_terminal_enabled ||
		    s.web_terminal_allow_root != S.root_allowed ||
		    s.web_terminal_allow_remote != S.remote_allowed ||
		    s.web_terminal_idle_seconds != S.idle || maintenance(&s) ||
		    !auth_secure_serial_ok(S.serial))
			begin_close();
	}
	if (!S.closing && !S.ready && now - S.since > 15000 && !S.diagnosed) {
		terminal_diagnostic(SBT_E_AUTH_TIMEOUT, 0);
		S.diagnosed = 1;
	}
	if (!S.closing && ((!S.ready && now - S.since > 15000) ||
			   now - S.last > (uint64_t)S.idle * 1000 ||
			   now - S.since > 1800000 || now - S.pong > 15000))
		begin_close();
	if (S.closing && !finished && now - S.closed_at > 2000) {
		pthread_mutex_lock(&worker.lock);
		if (worker.pid > 0)
			kill(worker.pid, SIGKILL);
		pthread_mutex_unlock(&worker.lock);
	}
	if (!S.closing && S.c && now - S.ping > 5000) {
		mg_ws_send(S.c, "", 0, WEBSOCKET_OP_PING);
		S.ping = now;
	}
	if (S.fd >= 0 && !S.closing) {
		for (unsigned budget = 0; S.qlen && budget < 4; budget++) {
			size_t n = 8 + ((size_t)S.queued[6] << 8) + S.queued[7];
			ssize_t sent = send(
				S.fd, S.queued, n, MSG_DONTWAIT | MSG_NOSIGNAL);
			if (sent == (ssize_t)n) {
				size_t left = S.qlen - n;
				memmove(S.queued, S.queued + n, left);
				erase(S.queued + left, n);
				S.qlen = left;
			} else {
				if (sent >= 0 ||
				    (errno != EAGAIN && errno != EINTR))
					begin_close();
				break;
			}
		}
		if (S.c) {
			if (S.qlen < 4096) {
				S.c->is_full = 0;
				S.input_blocked = 0;
			} else if (S.c->is_full) {
				if (!S.input_blocked)
					S.input_blocked = now;
				else if (now - S.input_blocked > 5000)
					begin_close();
			}
		}
		if (S.c && S.c->send.len > WS_HIGH - SBT_DATA - 16) {
			if (!S.blocked)
				S.blocked = now;
			else if (now - S.blocked > 2000)
				begin_close();
		} else {
			S.blocked = 0;
			for (unsigned budget = 0;
			     S.fd >= 0 && S.c && budget < 4;
			     budget++) {
				if (S.c->send.len > WS_HIGH - SBT_DATA - 16)
					break;
				unsigned char p[SBT_DATA + 8];
				ssize_t n = sbt_recv(S.fd, p, sizeof p);
				unsigned type;
				size_t length;
				if (n < 0) {
					if (n == -2 ||
					    (errno != EAGAIN && errno != EINTR))
						begin_close();
					break;
				}
				if (!n) {
					begin_close();
					break;
				}
				if (!sbt_parse(p, (size_t)n, &type, &length)) {
					begin_close();
					break;
				}
				if (type == SBT_OUTPUT && S.ready)
					mg_ws_send(S.c,
						   p + 8,
						   length,
						   WEBSOCKET_OP_BINARY);
				else if (type == SBT_READY && length == 4) {
					pthread_mutex_lock(&worker.lock);
					worker.shell = (pid_t)sbt_get32(p + 8);
					pthread_mutex_unlock(&worker.lock);
					S.ready = 1;
					mg_ws_send(S.c,
						   "{\"state\":\"connected\"}",
						   21,
						   WEBSOCKET_OP_TEXT);
				} else if (type == SBT_GROUP && length == 4) {
					pthread_mutex_lock(&worker.lock);
					worker.fg = (pid_t)sbt_get32(p + 8);
					pthread_mutex_unlock(&worker.lock);
				} else if (type == SBT_DENIED &&
					   (length == 0 || length == 8)) {
					unsigned reason =
						length ? sbt_get32(p + 8)
						       : SBT_E_UNKNOWN;
					unsigned error =
						length ? sbt_get32(p + 12) : 0;
					terminal_diagnostic(reason, error);
					S.diagnosed = 1;
					if (reason < 500)
						rate_ok(1);
					const char *failure =
						reason >= 500 && reason < 800
							? "{\"state\":"
							  "\"error\","
							  "\"message\":"
							  "\"Terminal session "
							  "setup failed; see "
							  "device "
							  "diagnostics\"}"
							: "{\"state\":"
							  "\"error\","
							  "\"message\":\"Linux "
							  "authentication "
							  "failed or "
							  "account "
							  "disallowed\"}";
					mg_ws_send(S.c,
						   failure,
						   strlen(failure),
						   WEBSOCKET_OP_TEXT);
					begin_close();
				} else if (type == SBT_EXIT && length == 4) {
					mg_ws_printf(S.c,
						     WEBSOCKET_OP_TEXT,
						     "{\"state\":\"exited\","
						     "\"exit_status\":%u}",
						     sbt_get32(p + 8));
				} else {
					begin_close();
					break;
				}
				if (S.c && S.c->send.len > S.send_peak)
					S.send_peak = S.c->send.len;
			}
		}
	}
	if (finished && (S.fd < 0 || S.closing)) {
		if (!S.ready && !S.diagnosed) {
			pthread_mutex_lock(&worker.lock);
			int status = worker.exit_status;
			pthread_mutex_unlock(&worker.lock);
			unsigned reason =
				status < 0	? (unsigned)-status
				: status == 100 ? SBT_E_TRANSPORT_DUP
				: status == 101 ? SBT_E_TRANSPORT_FLAGS
				: status == 102 ? SBT_E_HELPER_EXEC
				: status == 128 + SIGALRM ? SBT_E_AUTH_TIMEOUT
				: status >= 128		  ? SBT_E_HELPER_SIGNAL
							  : SBT_E_HELPER_EXIT;
			terminal_diagnostic(reason, 0);
			S.diagnosed = 1;
		}
		begin_close();
		if (!S.c) {
			erase(current, sizeof *current);
			free(current);
			current = NULL;
		}
	}
}

void terminal_shutdown(void)
{
	shutting_down = 1;
	erase(&attach, sizeof attach);
	if (current)
		begin_close();
}
