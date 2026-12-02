#!/bin/bash
# tests/test_rtprio_docker.sh - an app started from the menu gets the session's real-time priority limit (docs/SOUND.md, "Real-time priority for sound threads").
# In Debian 12 under Docker, as the login user (not root): the real loveos-session runs a fake menu that picks a native app, the real run_app.sh starts it, and the
# app's second thread asks for SCHED_FIFO 10 as PlayFont's audio thread does. With the unit's LimitRTPRIO (given to the container as its ulimit, which is what
# systemd sets on the service's process) it is granted, also in a program the menu itself runs (Settings > Device reports); with a limit of 0 it is refused,
# so the test can fail. This is not systemd and not the unit's 4.4 kernel. Prints NOT RUN and succeeds where Docker is missing.
set -eu
cd "$(dirname "$0")/.."
fail() { echo "FAIL: $*" >&2; exit 1; }
if ! command -v docker >/dev/null 2>&1; then echo "rtprio in Docker: NOT RUN (no docker)"; exit 0; fi
if ! docker info >/dev/null 2>&1; then echo "rtprio in Docker: NOT RUN (docker is not running)"; exit 0; fi
limit="$(sed -n 's/^LimitRTPRIO=//p' overlay/etc/systemd/system/loveos.service)"
[ -n "$limit" ] || fail "loveos.service sets no LimitRTPRIO"
IMAGE="${R3I6NOS_RTPRIO_IMAGE:-debian:bookworm}"

# shellcheck disable=SC2016  # the script is for the shell in the container
inner='set -eu
if ! command -v gcc >/dev/null 2>&1; then
    apt-get update -qq >/dev/null
    apt-get install -y -qq --no-install-recommends gcc libc6-dev >/dev/null 2>&1
fi
mkdir -p /tmp/t/run
cat > /tmp/t/probe.c <<"C"
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
static void *audio(void *arg) {
    struct sched_param p = {.sched_priority = 10};
    int e = pthread_setschedparam(pthread_self(), SCHED_FIFO, &p);
    struct rlimit r;
    getrlimit(RLIMIT_RTPRIO, &r);
    printf("limit %d: %s\n", (int)r.rlim_cur, e ? strerror(e) : "real time");
    return arg;
}
int main(void) {
    pthread_t t;
    if (pthread_create(&t, NULL, audio, NULL)) return 1;
    return pthread_join(t, NULL) ? 1 : 0;
}
C
gcc -Wall -Werror -pthread -o /tmp/t/probe /tmp/t/probe.c
cat > /tmp/t/menu <<"M"
#!/bin/sh
/tmp/t/probe > /tmp/t/from-menu
printf "native\t/tmp/t/app\n" > "$R3I6NOS_NEXT"
M
printf "#!/bin/sh\n/tmp/t/probe > /tmp/t/from-app\n" > /tmp/t/app
chmod 755 /tmp/t/menu /tmp/t/app
chmod 777 /tmp/t /tmp/t/run
useradd -m loveos
su_run() { setpriv --reuid=loveos --regid=loveos --clear-groups env R3I6NOS_NEXT_DIR=/tmp/t/run R3I6NOS_MENU_LOVE=/tmp/t/menu R3I6NOS_MENU=none R3I6NOS_WATCHER=/bin/true R3I6NOS_BATTERY=/none R3I6NOS_RUN_APP=/src/overlay/usr/local/bin/run_app.sh R3I6NOS_ONCE=1 /src/overlay/usr/local/bin/loveos-session; }
su_run
echo "menu $(cat /tmp/t/from-menu)"
echo "app $(cat /tmp/t/from-app)"'

run() { docker run --rm --ulimit "rtprio=$1" -v "$PWD":/src:ro "$IMAGE" bash -c "$inner"; }
got="$(run "$limit")" || fail "the run with a limit of $limit failed: $got"
echo "$got" | grep -qx "menu limit $limit: real time" || fail "the menu's own programs were not given real time: $got"
echo "$got" | grep -qx "app limit $limit: real time" || fail "the app was not given real time: $got"
got="$(run 0)" || fail "the run with no limit failed: $got"
echo "$got" | grep -qx "app limit 0: Operation not permitted" || fail "without the limit the app should be refused: $got"
echo "rtprio in Docker: ok (limit $limit reaches the menu's programs and a native app; refused at 0)"
