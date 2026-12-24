// SPDX-License-Identifier: GPL-3.0-or-later
#include "confine.h"

#include <cerrno>
#include <csignal>
#include <climits>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <string>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

namespace
{
constexpr __u64 Read = LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
constexpr __u64 Write = LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_TRUNCATE | LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR;

int version()
{
    return int(syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION));
}

struct Rules {
    int fd = -1;
    __u64 handled = 0;
    bool allow(int what, __u64 access) const
    {
        struct stat about;
        if (what < 0 || fstat(what, &about))
            return false;
        if (!S_ISDIR(about.st_mode)) // these are the ones that a file can have
            access &= LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_TRUNCATE | LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_IOCTL_DEV;
        landlock_path_beneath_attr rule{};
        rule.allowed_access = access & handled;
        rule.parent_fd = what;
        return !syscall(SYS_landlock_add_rule, fd, LANDLOCK_RULE_PATH_BENEATH, &rule, 0);
    }
    bool allow(const char *path, __u64 access) const
    {
        const int what = open(path, O_PATH | O_CLOEXEC);
        const bool good = allow(what, access);
        if (what >= 0)
            close(what);
        return good;
    }
};

bool confineFiles(int input, int work, const char *config, const char *program, bool gpu)
{
    const int abi = version();
    if (abi < 3)
        return false;
    landlock_ruleset_attr all{};
    all.handled_access_fs = Read | Write | LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK | LANDLOCK_ACCESS_FS_MAKE_SYM
        | LANDLOCK_ACCESS_FS_REFER | (abi >= 5 ? LANDLOCK_ACCESS_FS_IOCTL_DEV : 0);
    all.scoped = abi >= 6 ? LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL : 0;
    const size_t size = abi >= 6 ? sizeof all : offsetof(landlock_ruleset_attr, handled_access_net);
    const Rules rules{int(syscall(SYS_landlock_create_ruleset, &all, size, 0)), all.handled_access_fs};
    if (rules.fd < 0)
        return false;
    for (const char *path : {"/usr", "/lib", "/lib64", "/bin", "/nix/store"})
        rules.allow(path, Read | LANDLOCK_ACCESS_FS_EXECUTE);
    // no /etc/ImageMagick: a policy of the system could allow what ours doesn't
    for (const char *path : {"/etc/ld.so.cache", "/etc/ld.so.conf", "/etc/fonts", "/etc/ghostscript", "/etc/libreoffice", "/var/cache/fontconfig", "/var/lib/ghostscript", "/proc/self", "/proc/cpuinfo", "/proc/meminfo", "/proc/stat", "/sys/devices/system",
                             "/dev/urandom", "/dev/random"})
        rules.allow(path, Read);
    for (const char *path : {"/dev/null", "/dev/zero"})
        rules.allow(path, Read | Write);
    if (gpu) {
        for (const char *path : {"/dev/dri", "/dev/nvidia0", "/dev/nvidiactl", "/dev/nvidia-uvm", "/dev/nvidia-uvm-tools"})
            rules.allow(path, Read | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_IOCTL_DEV);
        for (const char *path : {"/sys/dev/char", "/sys/class/drm", "/sys/devices", "/sys/bus/pci", "/sys/module", "/proc/driver/nvidia", "/proc/devices", "/etc/OpenCL", "/etc/vulkan"})
            rules.allow(path, Read);
    }
    if (*config)
        rules.allow(config, Read);
    // LibreOffice is often in /opt, and a program needs what is beside it
    if (const std::string own = program; own.rfind("/usr/", 0))
        rules.allow(own.substr(0, own.rfind('/')).c_str(), Read | LANDLOCK_ACCESS_FS_EXECUTE);
    const bool good = (input < 0 || rules.allow(input, LANDLOCK_ACCESS_FS_READ_FILE)) && rules.allow(work, Read | Write) && !syscall(SYS_landlock_restrict_self, rules.fd, 0);
    close(rules.fd);
    return good;
}

// What the rules above don't cover: sockets, other processes, and changes to a file by its path
bool confineCalls(bool sockets)
{
#if defined(__x86_64__)
    constexpr unsigned Arch = AUDIT_ARCH_X86_64;
#elif defined(__aarch64__)
    constexpr unsigned Arch = AUDIT_ARCH_AARCH64;
#elif defined(__riscv) && __riscv_xlen == 64
    constexpr unsigned Arch = AUDIT_ARCH_RISCV64;
#else
    return false;
    constexpr unsigned Arch = 0;
#endif
    static constexpr unsigned Refused[] = {SYS_connect, SYS_ptrace, SYS_process_vm_readv, SYS_process_vm_writev, SYS_process_madvise, SYS_pidfd_getfd, SYS_pidfd_open, SYS_pidfd_send_signal, SYS_io_uring_setup, SYS_kill, SYS_tkill, SYS_rt_sigqueueinfo,
        SYS_fchmodat, SYS_fchownat, SYS_utimensat, SYS_setxattr, SYS_lsetxattr, SYS_fsetxattr, SYS_fremovexattr, SYS_removexattr, SYS_lremovexattr, SYS_mount, SYS_umount2, SYS_unshare, SYS_setns, SYS_add_key, SYS_keyctl, SYS_request_key, SYS_bpf, SYS_userfaultfd,
        SYS_perf_event_open, SYS_shmget, SYS_shmat, SYS_msgget, SYS_mq_open, SYS_syslog, 452 /* fchmodat2 */, 463 /* setxattrat */, 466 /* removexattrat */,
#ifdef __x86_64__
        SYS_chmod, SYS_chown, SYS_lchown, SYS_utime, SYS_utimes, SYS_futimesat,
#endif
    };
    std::vector<sock_filter> code{
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, Arch, 1, 0), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)), BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM), // x32
    };
    // LibreOffice and the driver of NVIDIA end at once without a socket where others could call them. They get one that is
    // nowhere, and are told that it worked: nobody can call them, and they can't call anybody. Only the kinds that do nothing
    // without a connection are allowed.
    const sock_filter refuse = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM);
    if (sockets)
        code.insert(code.end(), {
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_socket, 0, 8), BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[0])), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_UNIX, 0, 5),
            BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[1])), BPF_STMT(BPF_ALU | BPF_AND | BPF_K, 0xf), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SOCK_STREAM, 1, 0), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SOCK_SEQPACKET, 0, 1), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW), refuse,
        });
    else {
        code.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_socket, 0, 1));
        code.push_back(refuse);
    }
    for (const unsigned call : {SYS_bind, SYS_listen}) {
        code.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, call, 0, 1));
        code.push_back(sockets ? sock_filter BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO) : refuse);
    }
    for (const unsigned call : Refused) {
        code.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, call, 0, 1));
        code.push_back(refuse);
    }
    code.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
    const sock_fprog filter{static_cast<unsigned short>(code.size()), code.data()};
    return !prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &filter);
}

void limit(__rlimit_resource what, const char *text, rlim_t unit)
{
    const rlim_t most = strtoull(text, nullptr, 10) * unit;
    const rlimit both{most, what == RLIMIT_CPU ? most + 5 : most}; // the first ends it with a signal that says why
    if (most)
        setrlimit(what, &both);
}

void put(const char *path, const char *text)
{
    if (const int fd = open(path, O_WRONLY | O_CLOEXEC); fd >= 0) {
        if (write(fd, text, strlen(text)) < 0) // as good as it gets
            errno = 0;
        close(fd);
    }
}
}

bool Confine::possible()
{
    return version() >= 3;
}

int Confine::run(int argc, char **argv)
{
    if (argc < 10)
        return NoProgram;
    const char *input = argv[2], *work = argv[3], *config = argv[4], *program = argv[9];
    const bool gpu = !strcmp(argv[8], "gpu"), pipe = !strcmp(argv[8], "pipe");

    // alone, so that stopping it stops all that it started, and gone when the window is
    setsid();
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (*input) {
        const int file = open(input, O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
        struct stat about;
        if (file < 0 || fstat(file, &about) || !S_ISREG(about.st_mode) || dup2(file, Input) < 0) // the copy stays open for the engine
            return NoInput;
    } else
        close(Input);
    const int folder = open(work, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (folder < 0 || fchdir(folder))
        return NoWork;

    setpriority(PRIO_PROCESS, 0, 15); // what the person does on the computer comes first
    syscall(SYS_ioprio_set, 1, 0, (2 << 13) | 7);
    put("/proc/self/oom_score_adj", "1000"); // when memory ends, this ends, and nothing else does
    const rlimit none{1, 1}; // a broken file isn't a crash to report; 0 would still report it
    setrlimit(RLIMIT_CORE, &none);
#ifndef __SANITIZE_ADDRESS__
    limit(RLIMIT_DATA, argv[5], 1 << 20);
#endif
    limit(RLIMIT_FSIZE, argv[6], 1);
    limit(RLIMIT_CPU, argv[7], 1);

    // nothing of the session: engines read options from it. Numbers have a dot in C
    char here[PATH_MAX];
    if (!getcwd(here, sizeof here))
        return NoWork;
    clearenv();
    setenv("PATH", "/usr/local/bin:/usr/bin:/bin", 1);
    setenv("LC_ALL", "C.UTF-8", 1);
    for (const char *name : {"HOME", "TMPDIR", "MAGICK_TEMPORARY_PATH", "XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_RUNTIME_DIR"})
        setenv(name, here, 1);
    if (*config)
        setenv("MAGICK_CONFIGURE_PATH", config, 1);

    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || !confineFiles(*input ? Input : -1, folder, config, program, gpu) || !confineCalls(gpu || pipe)) {
        fprintf(stderr, "this system can't confine the engines\n");
        return Unconfined;
    }
    execv(program, argv + 9);
    return NoProgram;
}
