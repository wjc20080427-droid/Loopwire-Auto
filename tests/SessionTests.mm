#include "Bridge.hpp"
#include <cassert>

// The test executable also stands in for the game. No runtime files are used.
int main(int argc, char **argv) {
    @autoreleasepool {
        NSString *cwd = NSFileManager.defaultManager.currentDirectoryPath;
        if (argc == 3) {
            const int lock = atoi(argv[1]);
            const int extra = atoi(argv[2]);
            assert(getenv("LW_SESSION_TEST") && !strcmp(getenv("LW_SESSION_TEST"), "child"));
            assert([cwd.lastPathComponent isEqual:@"run"]);
            assert(fcntl(lock, F_GETFD) >= 0);
            assert(fcntl(extra, F_GETFD) == -1 && errno == EBADF);
            assert(launch::lockSession(cwd.stringByDeletingLastPathComponent) == -1);
            return 17;
        }
        assert(argc == 1);
        assert(mkdir("run", 0700) == 0);
        int extra = open("lock", O_CREAT|O_RDWR|O_EXCL, 0600);
        assert(extra >= 0);
        NSString *exe = [cwd stringByAppendingPathComponent:@"session-check"];
        for (int n = 0; n < 3; ++n) {
            pid_t child = -1;
            {
                bridge::detail::SessionLock session(cwd);
                assert(session.fd >= 0);
                auto err = bridge::detail::spawnPlayer(cwd, @[@"/nonexistent/loopwire-test"], @{}, session.fd, child);
                assert(err && child == -1);
                auto args = @[exe, @(session.fd).stringValue, @(extra).stringValue];
                err = bridge::detail::spawnPlayer(cwd, args, @{@"LW_SESSION_TEST":@"child"}, session.fd, child);
                assert(!err && child > 0 && child != getpid());
            }
            assert(bridge::detail::waitForPlayer(child) == 17);
            assert([NSFileManager.defaultManager.currentDirectoryPath isEqual:cwd]);
        }
        close(extra);
        bridge::detail::SessionLock remaining(cwd);
        assert(remaining.fd >= 0);
        puts("PASS: separate player, working directory, session lock, failure recovery and repeated launches.");
    }
}
