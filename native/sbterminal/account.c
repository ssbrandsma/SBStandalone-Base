/* Local SqueezeOS account-policy adapter. No PAM or separate password store.
 * All credential processing occurs in the short-lived privileged helper. */
#include "account.h"
#include "protocol.h"
#include "policy.h"
#include <pwd.h>
#include <shadow.h>
#include <crypt.h>
#include <sys/stat.h>
#include <poll.h>
#include <signal.h>
#include <time.h>
#include <stdio.h>

static void erase(void *data, size_t n)
{
	volatile unsigned char *p = data;
	while (n--)
		*p++ = 0;
}

int sbt_platform_supported(void)
{
	return sbt_platform_policy();
}

static int allowed_shell(const char *path)
{
	if (!path[0] || path[0] != '/' || !sbt_trusted(path, 0) ||
	    access(path, X_OK))
		return 0;
	/* Require a root-controlled shell entry when /etc/shells is present;
	 * otherwise the SqueezeOS BusyBox sh/ash defaults are the only
	 * fallback. */
	FILE *f = fopen("/etc/shells", "r");
	if (!f)
		return errno == ENOENT &&
		       (!strcmp(path, "/bin/sh") || !strcmp(path, "/bin/ash"));
	if (!sbt_trusted("/etc/shells", 0)) {
		fclose(f);
		return 0;
	}
	char line[512];
	int found = 0;
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!strcmp(line, path))
			found = 1;
	}
	fclose(f);
	return found;
}

static int hash_supported(const char *hash)
{
	if (!hash[0] || hash[0] == '!' || hash[0] == '*')
		return 0;
	if (hash[0] != '$')
		return strlen(hash) == 13; /* legacy DES, never empty */
	if (strncmp(hash, "$1$", 3) && strncmp(hash, "$5$", 3) &&
	    strncmp(hash, "$6$", 3))
		return 0;
	const char *rounds = strstr(hash, "rounds=");
	if (rounds) {
		char *end;
		errno = 0;
		unsigned long n = strtoul(rounds + 7, &end, 10);
		if (errno || *end != '$' || n < 1000 || n > 100000)
			return 0;
	}
	return strlen(hash) < 256;
}

static int verify(const char *name,
		  char *password,
		  int root_allowed,
		  sbt_account *a,
		  sbt_failure *failure)
{
	struct passwd record, *pw = NULL;
	char pwbuf[4096], shadowbuf[4096];
	int valid = 0, rc;
#define REJECT(reason, error)                                                  \
	do {                                                                   \
		sbt_fail(failure, SBT_E_##reason, (unsigned)(error));          \
		goto done;                                                     \
	} while (0)
	sbt_reason platform = sbt_platform_reason();
	if (platform != SBT_OK) {
		sbt_fail(failure, platform, 0);
		goto done;
	}
	rc = getpwnam_r(name, &record, pwbuf, sizeof pwbuf, &pw);
	if (rc)
		REJECT(ACCOUNT_LOOKUP, rc);
	if (!pw)
		REJECT(ACCOUNT_MISSING, 0);
	if (strlen(pw->pw_name) > 64 || strlen(pw->pw_dir) >= sizeof a->home ||
	    strlen(pw->pw_shell) >= sizeof a->shell || pw->pw_dir[0] != '/')
		REJECT(ACCOUNT_METADATA, 0);
	if (pw->pw_uid == 0 && (!root_allowed || strcmp(pw->pw_name, "root")))
		REJECT(POLICY_ROOT, 0);
	const char *shell = pw->pw_shell[0] ? pw->pw_shell : "/bin/sh";
	if (!allowed_shell(shell))
		REJECT(POLICY_SHELL, 0);
	if (pw->pw_uid != 0 && access("/etc/nologin", F_OK) == 0)
		REJECT(POLICY_NOLOGIN, 0);
	if (pw->pw_passwd[0] == '!' || pw->pw_passwd[0] == '*')
		REJECT(POLICY_LOCKED, 0);
	struct spwd shadow, *sp = NULL;
	const char *hash = pw->pw_passwd;
	if (!strcmp(hash, "x")) {
		if (!sbt_shadow_trusted())
			REJECT(POLICY_SHADOW_TRUST, 0);
		rc = getspnam_r(
			name, &shadow, shadowbuf, sizeof shadowbuf, &sp);
		if (rc)
			REJECT(SHADOW_LOOKUP, rc);
		if (!sp)
			REJECT(SHADOW_MISSING, 0);
		time_t now = time(NULL);
		long today = (long)(now / 86400);
		if (now < 1704067200)
			REJECT(POLICY_CLOCK, 0);
		if (sp->sp_lstchg == 0)
			REJECT(POLICY_MUST_CHANGE, 0);
		if (sp->sp_lstchg > today)
			REJECT(POLICY_FUTURE_DATE, 0);
		if (sp->sp_expire >= 0 && today >= sp->sp_expire)
			REJECT(POLICY_ACCOUNT_EXPIRED, 0);
		if (sp->sp_max >= 0 && sp->sp_lstchg >= 0 &&
		    today - sp->sp_lstchg > sp->sp_max)
			REJECT(POLICY_PASSWORD_EXPIRED, 0);
		hash = sp->sp_pwdp;
	}
	if (!hash[0])
		REJECT(POLICY_EMPTY, 0);
	if (hash[0] == '!' || hash[0] == '*')
		REJECT(POLICY_LOCKED, 0);
	if (!hash_supported(hash))
		REJECT(POLICY_HASH, 0);
	if (hash_supported(hash)) {
		struct crypt_data state;
		memset(&state, 0, sizeof state);
		errno=0;
		char *calculated = crypt_r(password, hash, &state);
		int crypt_error = errno;
		if (calculated && calculated[0] != '*') {
			size_t n = strlen(hash), m = strlen(calculated);
			unsigned diff = (unsigned)(n ^ m);
			for (size_t i = 0; i < n; i++)
				diff |= (unsigned char)(hash[i] ^
							(i < m ? calculated[i]
							       : 0));
			valid = !diff;
		}
		if (!valid)
			sbt_fail(failure,
				 calculated && calculated[0] != '*'
					 ? SBT_E_HASH_MISMATCH
					 : SBT_E_HASH_CRYPT,
				 calculated && calculated[0] != '*'
					 ? 0
					 : (unsigned)crypt_error);
		erase(&state, sizeof state);
	}
	if (valid) {
		a->uid = pw->pw_uid;
		a->gid = pw->pw_gid;
		snprintf(a->name, sizeof a->name, "%s", pw->pw_name);
		snprintf(a->home, sizeof a->home, "%s", pw->pw_dir);
		snprintf(a->shell, sizeof a->shell, "%s", shell);
		failure->reason = SBT_OK;
		failure->error = 0;
	}
done:
	erase(shadowbuf, sizeof shadowbuf);
	erase(pwbuf, sizeof pwbuf);
#undef REJECT
	return valid;
}

int sbt_authenticate(int fd, sbt_account *account, sbt_failure *failure)
{
	unsigned char packet[1024];
	unsigned type;
	size_t length;
	int ok = 0;
	struct pollfd p = {fd, POLLIN, 0};
	sbt_fail(failure, SBT_E_AUTH_FRAME, 0);
	int ready = poll(&p, 1, 15000);
	if (ready != 1)
		return sbt_fail(failure,
				ready == 0 ? SBT_E_AUTH_TIMEOUT
					   : SBT_E_AUTH_CANCELLED,
				ready < 0 ? (unsigned)errno : 0);
	ssize_t n = sbt_recv(fd, packet, sizeof packet);
	if (n <= 0 || !sbt_parse(packet, (size_t)n, &type, &length) ||
	    type != SBT_AUTH || length < 5 || length > 580)
		goto done;
	unsigned root = packet[8];
	char *name = (char *)packet + 9;
	size_t available = length - 1;
	char *zero = memchr(name, 0, available);
	if (!zero)
		goto done;
	size_t namesize = (size_t)(zero - name);
	char *password = zero + 1;
	size_t left = available - namesize - 1;
	char *end = memchr(password, 0, left);
	if (root > 1 || !namesize || namesize > 64 ||
	    strspn(name,
		   "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456"
		   "789_-.") != namesize ||
	    !end || end != password + left - 1 || end == password || left > 513)
		goto done;
	/* crypt rounds are bounded and alarm applies before any shell exists.
	 */
	alarm(15);
	ok = verify(name, password, (int)root, account, failure);
	alarm(0);
done:
	erase(packet, sizeof packet);
	return ok;
}

int sbt_enter_account(const sbt_account *a, sbt_failure *failure)
{
#ifdef SB_TERMINAL_TESTING
	if (getenv("SB_TERMINAL_TEST_TRANSITION_FAIL") &&
	    *getenv("SB_TERMINAL_TEST_TRANSITION_FAIL"))
		return sbt_fail(failure, SBT_E_IDENTITY_UID, EPERM);
#endif
	if (initgroups(a->name, a->gid))
		return sbt_fail(
			failure, SBT_E_IDENTITY_GROUPS, (unsigned)errno);
	if (setgid(a->gid))
		return sbt_fail(failure, SBT_E_IDENTITY_GID, (unsigned)errno);
	if (setuid(a->uid))
		return sbt_fail(failure, SBT_E_IDENTITY_UID, (unsigned)errno);
	if (getuid() != a->uid || geteuid() != a->uid || getgid() != a->gid ||
	    getegid() != a->gid)
		return sbt_fail(failure, SBT_E_IDENTITY_VERIFY, 0);
	if (chdir(a->home))
		return sbt_fail(failure, SBT_E_IDENTITY_HOME, (unsigned)errno);
	char home[540], user[90], logname[90], shell[540], argv0[520];
	snprintf(home, sizeof home, "HOME=%s", a->home);
	snprintf(user, sizeof user, "USER=%s", a->name);
	snprintf(logname, sizeof logname, "LOGNAME=%s", a->name);
	snprintf(shell, sizeof shell, "SHELL=%s", a->shell);
	const char *base = strrchr(a->shell, '/');
	snprintf(argv0, sizeof argv0, "-%s", base ? base + 1 : a->shell);
	char *args[] = {argv0, NULL};
	char *env[] = {home,
		       user,
		       logname,
		       shell,
		       "PATH=/usr/local/bin:/usr/bin:/bin:/usr/local/sbin:/usr/"
		       "sbin:/sbin",
		       "TERM=xterm",
		       "HISTFILE=/dev/null",
		       "HISTSIZE=0",
		       "LANG=C",
		       NULL};
	execve(a->shell, args, env);
	return sbt_fail(failure, SBT_E_SHELL_EXEC, (unsigned)errno);
}
