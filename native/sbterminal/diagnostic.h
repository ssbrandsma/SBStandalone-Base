/* Metadata-only diagnostics. Never add account names, paths supplied by users,
 * credentials, hashes, shell output or terminal bytes to these records. */
#ifndef SBT_DIAGNOSTIC_H
#define SBT_DIAGNOSTIC_H
#include <stdint.h>
// clang-format off
#define SBT_REASONS(X) \
    X(UNKNOWN,1,environment) \
    X(ENV_PRIVILEGE,100,environment) \
    X(ENV_LOGIN,101,environment) \
    X(ENV_VERSION,102,environment) \
    X(ENV_PASSWD,103,environment) \
    X(ENV_PAM,104,environment) \
    X(ENV_NSS,105,environment) \
    X(ENV_IPC,106,environment) \
    X(ENV_FDS,107,environment) \
    X(ENV_CORE,108,environment) \
    X(ENV_PARENT,109,environment) \
    X(ENV_PIPE,110,environment) \
    X(ENV_FORK,111,environment) \
    X(ACCOUNT_LOOKUP,200,account) \
    X(ACCOUNT_MISSING,201,account) \
    X(ACCOUNT_METADATA,202,account) \
    X(SHADOW_LOOKUP,203,account) \
    X(SHADOW_MISSING,204,account) \
    X(POLICY_ROOT,300,policy) \
    X(POLICY_SHELL,301,policy) \
    X(POLICY_NOLOGIN,302,policy) \
    X(POLICY_SHADOW_TRUST,303,policy) \
    X(POLICY_CLOCK,304,policy) \
    X(POLICY_MUST_CHANGE,305,policy) \
    X(POLICY_FUTURE_DATE,306,policy) \
    X(POLICY_ACCOUNT_EXPIRED,307,policy) \
    X(POLICY_PASSWORD_EXPIRED,308,policy) \
    X(POLICY_EMPTY,309,policy) \
    X(POLICY_LOCKED,310,policy) \
    X(POLICY_HASH,311,policy) \
    X(HASH_CRYPT,400,hash) \
    X(HASH_MISMATCH,401,hash) \
    X(AUTH_TIMEOUT,410,authentication) \
    X(AUTH_FRAME,411,authentication) \
    X(AUTH_CANCELLED,412,authentication) \
    X(PTY_OPEN,500,pty) \
    X(PTY_NONBLOCK,501,pty) \
    X(PTY_OWNER,502,pty) \
    X(PTY_SECURETTY,503,pty) \
    X(PTY_PROOF_PIPE,504,pty) \
    X(PTY_FORK,505,pty) \
    X(PTY_SESSION,506,pty) \
    X(PTY_CONTROL,507,pty) \
    X(PTY_STDIO,508,pty) \
    X(PTY_FDS,509,pty) \
    X(IDENTITY_GROUPS,600,identity) \
    X(IDENTITY_GID,601,identity) \
    X(IDENTITY_UID,602,identity) \
    X(IDENTITY_VERIFY,603,identity) \
    X(IDENTITY_HOME,604,identity) \
    X(SHELL_EXEC,700,shell) \
    X(SHELL_PROOF_TIMEOUT,701,shell) \
    X(SHELL_PROOF_DATA,702,shell) \
    X(SHELL_PREEXEC_SIGNAL,703,shell) \
    X(TRANSPORT_SOCKET,800,transport) \
    X(TRANSPORT_FORK,801,transport) \
    X(TRANSPORT_DUP,802,transport) \
    X(TRANSPORT_FLAGS,803,transport) \
    X(HELPER_EXEC,804,transport) \
    X(HELPER_EXIT,805,transport) \
    X(HELPER_SIGNAL,806,transport)
// clang-format on

typedef enum {
	SBT_OK = 0,

#define SBT_ENUM(name, value, stage) SBT_E_##name = value,
	SBT_REASONS(SBT_ENUM)
#undef SBT_ENUM
} sbt_reason;

typedef struct {
	sbt_reason reason;
	unsigned error;
} sbt_failure;

static inline int sbt_fail(sbt_failure *f, sbt_reason reason, unsigned error)
{
	f->reason = reason;
	f->error = error;
	return 0;
}

static inline const char *sbt_reason_name(unsigned reason)
{
	switch (reason) {
#define SBT_NAME(name, value, stage)                                           \
	case value:                                                            \
		return #name;
		SBT_REASONS(SBT_NAME)
#undef SBT_NAME
	default:
		return "UNKNOWN";
	}
}

static inline const char *sbt_reason_stage(unsigned reason)
{
	switch (reason) {
#define SBT_STAGE(name, value, stage)                                          \
	case value:                                                            \
		return #stage;
		SBT_REASONS(SBT_STAGE)
#undef SBT_STAGE
	default:
		return "environment";
	}
}
#endif
