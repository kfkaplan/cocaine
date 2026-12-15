#!/bin/sh
# Runs every guest test program under cocaine and compares its output and exit
# status with a reference build of the same source.
#
# Most tests are plain C, so the reference is a native build for this Mac.
# The Intel-only tests (x87, SSE) have nothing native to compare with; their
# reference is a 64-bit Intel build run under Rosetta, which has both.
#
# usage: run.sh <path to cocaine> [work directory]
set -u

cocaine=${1:?usage: run.sh <path to cocaine> [work directory]}
here=$(cd "$(dirname "$0")" && pwd)
checkout=$(cd "$here/.." && pwd)
work=${2:-$(mktemp -d)}
mkdir -p "$work"

# Guests never see this Mac's own ~/Library: cocaine keeps theirs in the
# system root. The launcher keeps its checkout there, so a guest handed a test
# file from it, or started in or writing to a folder in it, would find
# nothing. Then the tests run from a copy, with a work folder, in the
# temporary folder, which guests see as it is; removed at the end.
case "$here/" in
  "$HOME/Library/"*)
    stage=$(mktemp -d "${TMPDIR:-/tmp}/cocaine-tests.XXXXXX")
    trap 'rm -rf "$stage"' EXIT
    cp -R "$here" "$stage/tests"
    here=$stage/tests
    case "$work/" in
      "$HOME/Library/"*) work=$stage/work && mkdir -p "$work" ;;
    esac
    cd "$stage" || exit 1
    ;;
esac

pass=0
fail=0
skip=0

# The checks run side by side, each a background job that writes its lines
# to a file of its own: COCAINE_TEST_JOBS at once (default: one for each
# performance core of this Mac). Each guest session keeps its own /var/run
# and Security module folder (kernel/paths.h), so sessions don't trip over
# each other. The files are shown in order at the end, and the totals counted
# from their "ok", "FAIL" and "skip" lines.
jobs_max=${COCAINE_TEST_JOBS:-$(sysctl -n hw.perflevel0.physicalcpu 2>/dev/null || sysctl -n hw.ncpu)}
[ "${jobs_max:-0}" -ge 1 ] 2>/dev/null || jobs_max=4
results=$work/results
rm -rf "$results"
mkdir -p "$results"
job_number=0
running=
# next_out: names the next job's file of results, in $out.
next_out() {
  job_number=$((job_number + 1))
  out=$results/$(printf '%04d' $job_number)
}
# started: notes the job just put in the background.
started() {
  running="$running $!"
}
# throttle: waits until fewer than $jobs_max jobs are running.
throttle() {
  while :; do
    still=
    count=0
    for p in $running; do
      if kill -0 "$p" 2>/dev/null; then
        still="$still $p"
        count=$((count + 1))
      fi
    done
    running=$still
    [ $count -lt "$jobs_max" ] && return
    sleep 0.2
  done
}

# No window of cocaine's own while testing: the guest's display isn't shown.
export COCAINE_NO_VIEWER=1
# And never this Mac's file picker: a guest's open or save panel is answered
# "cancel" unless a test names an answer (COCAINE_PICK_ANSWER or these two).
export COCAINE_PICK_OPEN=
export COCAINE_PICK_SAVE=
unset COCAINE_PICK_REAL
# The clicks below are for the 1280 x 1024 desktop Leopard has on its own.
export COCAINE_DISPLAY=1280x1024

have_rosetta=no
arch -x86_64 /usr/bin/true 2>/dev/null && have_rosetta=yes

# reference <test> <kind>: builds the reference program for one test.
# Some Macs run system tweaks that print a line or two from every program
# started, the reference builds and cocaine alike, stamped with the time and
# process number. They say nothing about the test, so they're left out.
drop_noise() {
  grep -a -v -E '\[(AppleSharpener|BlurTweak)\] ' "$1" > "$1.kept"
  mv "$1.kept" "$1"
}

reference() {
  arch_flags=
  [ "$2" = rosetta ] && arch_flags="-arch x86_64 -msse3"
  clang $arch_flags -O1 -ffp-contract=off -fsigned-char -DRT_HOST -I"$here/guest" \
    "$here/guest/$1.c" "$here/guest/rt.c" "$here/guest/host_shim.c" -o "$work/$1.host"
}

# The reference builds first, all at once; then each test binary, two ways.
for entry in hello:native t_int:native t_fp:native t_fma:native t_altivec:native \
  t_signal:native t_x87:rosetta t_sse:rosetta; do
  test=${entry%%:*}
  kind=${entry##*:}
  [ -f "$here/guest/$test.c" ] || continue
  [ "$kind" = rosetta ] && [ "$have_rosetta" = no ] && continue
  (
    if reference "$test" "$kind"; then
      COCAINE_TEST=yes "$work/$test.host" alpha "two words" 3 >"$work/$test.expected" 2>&1
      echo $? > "$work/$test.status"
      drop_noise "$work/$test.expected"
    fi
  ) &
done
wait

for entry in hello:native t_int:native t_fp:native t_fma:native t_altivec:native \
  t_signal:native t_x87:rosetta t_sse:rosetta; do
  test=${entry%%:*}
  kind=${entry##*:}
  [ -f "$here/guest/$test.c" ] || continue
  if [ "$kind" = rosetta ] && [ "$have_rosetta" = no ]; then
    echo "skip  $test: needs Rosetta for its reference build" > "$results/0000-$test"
    continue
  fi
  if [ ! -f "$work/$test.status" ]; then
    echo "FAIL  $test: the reference build failed" > "$results/0000-$test"
    continue
  fi
  expected_status=$(cat "$work/$test.status")

  for bin in "$here"/bin/*/"$test" "$here"/bin/*/"$test"_*; do
    [ -f "$bin" ] || continue
    cpu=$(basename "$(dirname "$bin")")
    # Guest code runs two ways: translated to ARM64, which is the usual
    # one, and interpreted. Each must match the reference by itself.
    for way in translated interpreted; do
      name="$cpu/$(basename "$bin"), $way"
      actual=$work/$(echo "$name" | tr '/, ' '---').actual
      jit=1
      [ "$way" = interpreted ] && jit=0
      throttle; next_out
      (
        COCAINE_JIT=$jit COCAINE_TEST=yes "$cocaine" "$bin" alpha "two words" 3 >"$actual" 2>&1
        status=$?
        drop_noise "$actual"
        if [ "$status" -eq "$expected_status" ] && cmp -s "$work/$test.expected" "$actual"; then
          echo "ok    $name"
        else
          echo "FAIL  $name (exit $status, expected $expected_status)"
          diff "$work/$test.expected" "$actual" | head -20
        fi
      ) >"$out" 2>&1 &
      started
    done
  done
done

# Real Mac OS X programs, run from an imported system root if there is one.
root=$checkout/sysroots/10.5
# real <arch> <expected output> <program inside the root> [arguments...]
real() {
  throttle; next_out
  real_now "$@" >"$out" 2>&1 &
  started
}
real_now() {
  arch=$1 expected=$2 program=$3
  shift 3
  name="$arch$program $*"
  actual=$("$cocaine" --arch "$arch" --sysroot "$root" "$root$program" "$@" 2>/dev/null)
  # printf, not echo: the names contain backslashes that echo would interpret.
  if [ "$actual" = "$expected" ]; then
    printf 'ok    %s\n' "$name"
    pass=$((pass + 1))
  else
    printf 'FAIL  %s\n  expected: %s\n  actual:   %s\n' "$name" "$expected" "$actual"
    fail=$((fail + 1))
  fi
}
if [ -f "$root/usr/lib/dyld" ]; then
  version=$(/usr/libexec/PlistBuddy -c 'Print :ProductVersion' \
    "$root/System/Library/CoreServices/SystemVersion.plist")
  for arch in ppc i386; do
    real $arch "hello world" /bin/echo hello world
    real $arch "42" /bin/expr 6 '*' 7
    real $arch "pi is 3.14159, to 5 places" /usr/bin/printf 'pi is %.5f, to %d places\n' 3.14159265 5
    real $arch "1.4142 AWK" /usr/bin/awk 'BEGIN { printf "%.4f %s\n", sqrt(2), toupper("awk") }'
    real $arch "$(wc -l <"$here/guest/rt.c" | tr -d ' ')" /usr/bin/awk 'END { print NR }' "$here/guest/rt.c"
    real $arch "Darwin 9.0.0" /usr/bin/uname -sr
    # CoreFoundation, then Foundation with the Objective-C runtime.
    real $arch "$version" /usr/bin/sw_vers -productVersion
    real $arch "Mac OS X" /usr/bin/defaults read /System/Library/CoreServices/SystemVersion ProductName
    if [ -f "$root/usr/bin/python2.5" ]; then
      if [ "$arch" = i386 ]; then
        for jit in 1 0; do
          throttle; next_out
          (
          log="$work/pattern-$jit.log"
          actual=$(COCAINE_JIT=$jit PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
            "$root/usr/bin/python2.5" -c "$(cat "$here/guest/pattern.py")" 2>"$log")
          status=$?
          if [ "$status" -eq 0 ] && [ "$actual" = "pattern fill ok" ]; then
            echo "ok    i386 pattern fill (JIT $jit)"
            pass=$((pass + 1))
          else
            echo "FAIL  i386 pattern fill (JIT $jit): $actual"
            drop_noise "$log"
            cat "$log"
            fail=$((fail + 1))
          fi
          ) >"$out" 2>&1 &
          started
        done
      fi
      throttle; next_out
      (
      log="$work/file-metadata-$arch.log"
      actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/appledouble.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "file metadata ok" ]; then
        echo "ok    $arch file metadata"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch file metadata: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      throttle; next_out
      (
      log="$work/volume-metadata-$arch.log"
      actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/volume.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "volume metadata ok" ]; then
        echo "ok    $arch volume metadata"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch volume metadata: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      throttle; next_out
      (
      log="$work/agl-$arch.log"
      actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/agl.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "AGL compatibility ok" ]; then
        echo "ok    $arch AGL compatibility"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch AGL compatibility: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      for fps in default 60 0 low-60 low-1 low-0; do
        throttle; next_out
        (
        log="$work/gl-pacing-$arch-$fps.log"
        if [ "$fps" = default ]; then
          actual=$(env -u COCAINE_GL_FPS -u COCAINE_GL_LOW_LATENCY PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
            "$root/usr/bin/python2.5" -c "$(cat "$here/guest/gl-pacing.py")" "$fps" 2>"$log")
        elif [ "$fps" = low-60 ] || [ "$fps" = low-1 ] || [ "$fps" = low-0 ]; then
          actual=$(COCAINE_GL_LOW_LATENCY=1 COCAINE_GL_FPS="${fps#low-}" PYTHONDONTWRITEBYTECODE=1 \
            "$cocaine" --arch "$arch" --sysroot "$root" \
            "$root/usr/bin/python2.5" -c "$(cat "$here/guest/gl-pacing.py")" "$fps" 2>"$log")
        else
          actual=$(env -u COCAINE_GL_LOW_LATENCY COCAINE_GL_FPS="$fps" PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
            "$root/usr/bin/python2.5" -c "$(cat "$here/guest/gl-pacing.py")" "$fps" 2>"$log")
        fi
        status=$?
        if [ "$status" -eq 0 ] && [ "$actual" = "GL pacing ok" ]; then
          echo "ok    $arch GL pacing ($fps)"
          pass=$((pass + 1))
        else
          echo "FAIL  $arch GL pacing ($fps): $actual"
          drop_noise "$log"
          cat "$log"
          fail=$((fail + 1))
        fi
        ) >"$out" 2>&1 &
        started
      done
      for api in agl cgl; do
        for initial in 0 1; do
          throttle; next_out
          (
          log="$work/gl-pacing-live-$arch-$api-$initial.log"
          if python3 "$here/gl-pacing-live.py" "$cocaine" "$root" "$arch" "$api" "$initial" >"$log" 2>&1; then
            echo "ok    $arch live $api pacing (initial $initial)"
            pass=$((pass + 1))
          else
            echo "FAIL  $arch live $api pacing (initial $initial)"
            cat "$log"
            fail=$((fail + 1))
          fi
          ) >"$out" 2>&1 &
          started
        done
      done
      for latency in 0 1 order; do
        throttle; next_out
        (
        log="$work/cgl-$arch-$latency.log"
        if [ "$latency" = order ]; then
          actual=$(COCAINE_GL_LOW_LATENCY=1 COCAINE_GL_FPS=2 PYTHONDONTWRITEBYTECODE=1 \
            "$cocaine" --arch "$arch" --sysroot "$root" \
            "$root/usr/bin/python2.5" -c "$(cat "$here/guest/cgl.py")" pacing-order 2>"$log")
        else
          actual=$(env -u COCAINE_GL_FPS COCAINE_GL_LOW_LATENCY="$latency" PYTHONDONTWRITEBYTECODE=1 \
            "$cocaine" --arch "$arch" --sysroot "$root" \
            "$root/usr/bin/python2.5" -c "$(cat "$here/guest/cgl.py")" 2>"$log")
        fi
        status=$?
        if [ "$status" -eq 0 ] && [ "$actual" = "CGL compatibility ok" ]; then
          echo "ok    $arch CGL compatibility (low latency $latency)"
          pass=$((pass + 1))
        else
          echo "FAIL  $arch CGL compatibility (low latency $latency): $actual"
          drop_noise "$log"
          cat "$log"
          fail=$((fail + 1))
        fi
        ) >"$out" 2>&1 &
        started
      done
      throttle; next_out
      (
      log="$work/midi-$arch.log"
      actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/midi.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "MIDI audio compatibility ok" ]; then
        echo "ok    $arch MIDI audio compatibility"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch MIDI audio compatibility: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      throttle; next_out
      (
      log="$work/speech-$arch.log"
      audio="$(cd "$work" && pwd)/speech-$arch.raw"
      actual=$(COCAINE_AUDIO_DUMP="$audio" PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/speech.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "speech audio compatibility ok" ] &&
        python3 -c 'import array, sys; a = array.array("f"); a.frombytes(open(sys.argv[1], "rb").read()); sys.exit(not any(abs(x) > 0.001 for x in a))' "$audio"; then
        echo "ok    $arch speech audio compatibility"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch speech audio compatibility: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      throttle; next_out
      (
      log="$work/sysctl-$arch.log"
      actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/sysctl.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "process name sysctl ok" ]; then
        echo "ok    $arch process name sysctl"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch process name sysctl: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      throttle; next_out
      (
      log="$work/task-for-pid-$arch.log"
      actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/task-for-pid.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "task_for_pid ok" ]; then
        echo "ok    $arch task_for_pid"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch task_for_pid: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      # Asynchronous file I/O, which QuickTime reads movie data with.
      throttle; next_out
      (
      log="$work/aio-$arch.log"
      actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/aio.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "aio ok" ]; then
        echo "ok    $arch asynchronous I/O"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch asynchronous I/O: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      # Use Leopard's own sample movie, without changing its media.
      if [ -f "$root/System/Library/Compositions/Fish.mov" ]; then
        for movie_mode in path descriptor; do
          throttle; next_out
          (
          log="$work/quicktime-movie-$arch-$movie_mode.log"
          actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
            "$root/usr/bin/python2.5" -c "$(cat "$here/guest/quicktime-movie.py")" \
            "$movie_mode" 2>"$log")
          status=$?
          if [ "$status" -eq 0 ] && [ "$actual" = "QuickTime movie ok" ]; then
            echo "ok    $arch QuickTime movie frames ($movie_mode)"
            pass=$((pass + 1))
          else
            echo "FAIL  $arch QuickTime movie frames ($movie_mode): $actual"
            drop_noise "$log"
            cat "$log"
            fail=$((fail + 1))
          fi
          ) >"$out" 2>&1 &
          started
        done
      else
        next_out
        echo "skip  $arch QuickTime movie frames (Fish.mov not installed)" > "$out"
      fi
      # Several permission questions in one system call, as Carbon asks them.
      throttle; next_out
      (
      log="$work/access-extended-$arch.log"
      actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/access-extended.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "access_extended ok" ]; then
        echo "ok    $arch access_extended"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch access_extended: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      # Cocoa documents saved onto files that are already there, which goes
      # through Carbon's FSPathReplaceObject. No window is opened.
      throttle; next_out
      (
      log="$work/save-$arch.log"
      actual=$(PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
        "$root/usr/bin/python2.5" -c "$(cat "$here/guest/save.py")" 2>"$log")
      status=$?
      if [ "$status" -eq 0 ] && [ "$actual" = "document save ok" ]; then
        echo "ok    $arch document save onto an existing file"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch document save onto an existing file: $actual"
        drop_noise "$log"
        cat "$log"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
    fi
    # Processes: the shell forks, runs programs and scripts, pipes them
    # together and traps signals; arch starts programs for the other CPU.
    mkdir -p "$work/procs-$arch"
    real $arch "$(cat "$here/guest/procs.expected")" /bin/sh "$here/guest/procs.sh" "$work/procs-$arch"
    # A real system daemon: Apple's notifyd, started on demand by the session
    # server, answering a client's requests. (The value reads back as 0
    # because Leopard's notifyd forgets a name once nobody is registered for
    # it; what matters is that every request gets an answer, not "Failed".)
    real $arch "$(printf 'cocaine.test 0\nposted: 0')" /bin/sh -c \
      '/usr/bin/notifyutil -s cocaine.test 42 -g cocaine.test -p cocaine.test; echo "posted: $?"'
    # Three of Apple's daemons at once. The directory daemon knows the person
    # running the tests, by name; then one program waits for a notification
    # that another posts, which takes the directory daemon (to find the
    # user), dirhelper (for the user's temporary folder, which it collects
    # its port for over launchd's socket) and notifyd.
    real $arch "$(id -un) staff" /bin/sh -c 'echo $(/usr/bin/id -un) $(/usr/bin/id -gn)'
    real $arch "$(printf 'cocaine.ping\nwaiter finished: 0')" /bin/sh "$here/guest/notify.sh"
    # Windows need Apple's window server, font server and login window. The
    # Intel halves of the last two are stored encrypted, so the Intel test
    # depends on whether the keys to them have been supplied (see the README).
    windows=yes
    if [ $arch = i386 ] && [ -z "${COCAINE_OSK:-}" ] && [ ! -s "$root/.cocaine/osk" ]; then
      windows=no
    fi
    if [ $windows = yes ]; then
      # A real application with a window, and all three of those started
      # for it. Some seconds in, cocaine's input system clicks the mouse and
      # types 8 and 9; the test is that Calculator, as the application in
      # front, is handed the press of the 8 key (key code 28, 0x1c) by the
      # window server. The Intel half is emulated more slowly, so it is
      # given longer.
      throttle; next_out
      (
      after=20
      [ $arch = i386 ] && after=30
      log="$work/calculator-$arch.log"
      COCAINE_POKE=360,784,$after COCAINE_NOTE_MSG=29330 "$cocaine" --arch $arch --sysroot "$root" \
        "$root/Applications/Calculator.app" > "$log" 2>&1 &
      app=$!
      typed=no
      for second in $(seq 1 $((after + 30))); do
        sleep 1
        # (The window server writes events most significant byte first on
        # both CPUs, so an Intel guest's log shows them the other way round.)
        if grep -a -q -e "00014037 0000000a.*00014009 0000001c" \
          -e "37400100 0a000000.*09400100 1c000000" "$log"; then
          typed=yes
          break
        fi
        kill -0 $app 2>/dev/null || break
      done
      kill $app 2>/dev/null
      wait $app 2>/dev/null
      if [ $typed = yes ]; then
        echo "ok    $arch Calculator.app opens a window and takes a typed key"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch Calculator.app was not handed a typed key"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
      if [ -f "$root/usr/bin/python2.5" ]; then
        # Open and save panels. A guest's panel is a hollow one, and running
        # it asks this Mac's file picker; here the picker's stand-in answers
        # from a file the test rewrites before each panel, and notes every
        # request it gets. A test passes only if the notes hold as many
        # requests as panels were run: one that never reached the picker
        # can't. Everything is kept in /tmp, which guest and host see alike.
        throttle; next_out
        (
        panel_work=$(cd "$(mktemp -d /tmp/cocaine-panel-test.XXXXXX)" && pwd -P)
        log="$work/panels-$arch.log"
        actual=$(COCAINE_PICK_ANSWER="$panel_work/answer" COCAINE_PICK_LOG="$panel_work/requests" \
          PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
          "$root/usr/bin/python2.5" -c "$(cat "$here/guest/panels.py")" "$panel_work" "$root" "$HOME" 2>"$log")
        status=$?
        asked=$(grep -c '^request' "$panel_work/requests" 2>/dev/null)
        # Also, from outside: the saved file is on this Mac where the picker
        # said, the refused places were said to be out of reach, and nothing
        # was written to them or to their twins in the system root.
        stray=
        for refused in "$HOME/Library/cocaine-panel-test-refused.txt" "$HOME/.cocaine-panel-test-refused" \
          "$root$HOME/Library/cocaine-panel-test-refused.txt" "$root$HOME/.cocaine-panel-test-refused" \
          "$root/Applications/cocaine-panel-test-refused.txt" /Applications/cocaine-panel-test-refused.txt; do
          [ -e "$refused" ] && stray="$stray $refused"
        done
        if [ "$status" -eq 0 ] && [ "$actual" = "panels ok $asked" ] && [ "${asked:-0}" -ge 20 ] &&
          [ "$(cat "$panel_work/saved by the guest.txt" 2>/dev/null)" = "written by the guest" ] &&
          [ "$(grep -c "the file picker: this app can't reach that place" "$log")" -eq 4 ] && [ -z "$stray" ]; then
          echo "ok    $arch open and save panels ($asked requests to the picker)"
          pass=$((pass + 1))
        else
          echo "FAIL  $arch open and save panels: $actual (${asked:-no} requests to the picker${stray:+; written:$stray})"
          drop_noise "$log"
          cat "$log"
          fail=$((fail + 1))
        fi
        rm -rf "$panel_work"
        ) >"$out" 2>&1 &
        started

        # A real application's panels, TextEdit's: Open is cancelled, and the
        # Apple menu must still open afterwards (a panel once left the window
        # server unable to track the mouse, which only a menu showed). Then a
        # file is opened, a letter typed and saved over it, and Save As writes
        # the same text under another name. A session whose daemons didn't
        # start says nothing about panels, so that is tried once more.
        throttle; next_out
        (
        textedit_panels() {
          dir=$(cd "$(mktemp -d /tmp/cocaine-panel-test.XXXXXX)" && pwd -P)
          printf 'cocaine picker test\n' > "$dir/in.txt"
          : > "$dir/answer"
          start=12
          [ $arch = i386 ] && start=18
          script="wait $start; key 31 111 100000; wait 3; shot $dir/before.raw; click 20 11; wait 2; shot $dir/menu.raw"
          script="$script; key 53 27; wait 1.5; key 31 111 100000; wait 5; key 7 120; wait 1; key 1 115 100000"
          script="$script; wait 3; key 1 83 120000; wait 5; shot $dir/end.raw"
          COCAINE_PICK_ANSWER="$dir/answer" COCAINE_PICK_LOG="$dir/requests" COCAINE_SCRIPT="$script" \
            "$cocaine" --arch $arch --sysroot "$root" "$root/Applications/TextEdit.app" > "$dir/app.log" 2>&1 &
          app=$!
          session_log="$(getconf DARWIN_USER_TEMP_DIR)cocaine-session-$app.log"
          told=0
          for tick in $(seq 1 $(((start + 50) * 4))); do
            sleep 0.25
            asked=$(grep -c '^request' "$dir/requests" 2>/dev/null)
            if [ "${asked:-0}" -ne "$told" ]; then
              # The next panel's answer: the file to open, then the name to save as.
              [ "$asked" -eq 1 ] && printf '%s\n' "$dir/in.txt" > "$dir/answer"
              [ "$asked" -eq 2 ] && printf '%s\n' "$dir/out.txt" > "$dir/answer"
              told=$asked
            fi
            [ -s "$dir/end.raw" ] && break
            kill -0 $app 2>/dev/null || break
          done
          alive=no
          [ -s "$dir/end.raw" ] && kill -0 $app 2>/dev/null && alive=yes
          kill $app 2>/dev/null
          wait $app 2>/dev/null
          menu=$(python3 -c 'import sys
a, b = (open(p, "rb").read() for p in sys.argv[1:3])
w = 1280
print(sum(a[(y * w + x) * 4:(y * w + x) * 4 + 4] != b[(y * w + x) * 4:(y * w + x) * 4 + 4]
          for y in range(340) for x in range(300)) if len(a) == len(b) == w * 1024 * 4 else -1)' \
            "$dir/before.raw" "$dir/menu.raw" 2>/dev/null)
          bad=$(cat "$dir/app.log" "$session_log" 2>/dev/null |
            grep -a -c -e 'access lock failed' -e 'CGSAddTrackingRect' -e 'invalid context' -e 'unmapped')
          result=1
          if grep -a -q -e 'session was not ready in time' -e 'keeps failing' "$session_log" "$dir/app.log" 2>/dev/null; then
            result=2
            why="the session did not start"
          elif [ "$alive" = yes ] && [ "$told" -eq 3 ] && [ "${menu:-0}" -gt 50000 ] && [ "$bad" -eq 0 ] &&
            [ "$(cat "$dir/in.txt")" = "xcocaine picker test" ] && cmp -s "$dir/in.txt" "$dir/out.txt"; then
            result=0
          else
            why="alive $alive, $told of 3 panels reached the picker, Apple menu $menu pixels, $bad error lines"
            why="$why, opened file now '$(head -c 40 "$dir/in.txt")', saved copy '$(head -c 40 "$dir/out.txt" 2>/dev/null)'"
            drop_noise "$dir/app.log"
            tail -20 "$dir/app.log"
          fi
          rm -rf "$dir"
          return $result
        }
        textedit_panels
        result=$?
        if [ $result -eq 2 ]; then
          sleep 5
          textedit_panels
          result=$?
        fi
        if [ $result -eq 0 ]; then
          echo "ok    $arch TextEdit.app opens, saves and saves as through the file picker"
          pass=$((pass + 1))
        else
          echo "FAIL  $arch TextEdit.app and the file picker: $why"
          fail=$((fail + 1))
        fi
        ) >"$out" 2>&1 &
        started

        # The guest ends while the picker is up: the picker's helper must go
        # with it. First by the guest's own doing, one thread calling exit
        # while the main one waits in the panel; then ended from outside, as
        # closing cocaine's window does.
        throttle; next_out
        (
        dir=$(cd "$(mktemp -d /tmp/cocaine-panel-test.XXXXXX)" && pwd -P)
        : > "$dir/in.txt"
        began=$(date +%s)
        COCAINE_PICK_OPEN="$dir/in.txt" COCAINE_PICK_DELAY=60 COCAINE_PICK_LOG="$dir/left" \
          PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
          "$root/usr/bin/python2.5" -c "$(cat "$here/guest/panel-wait.py")" exit > "$dir/exit.log" 2>&1 &
        app=$!
        wait $app
        status=$?
        left=no
        [ $status -eq 7 ] && [ $(($(date +%s) - began)) -lt 20 ] && [ "$(grep -c '^request' "$dir/left" 2>/dev/null)" = 1 ] &&
          [ -z "$(pgrep -f -- "--pick --session cocaine\.session\.$app\." 2>/dev/null)" ] && left=yes
        COCAINE_PICK_OPEN="$dir/in.txt" COCAINE_PICK_DELAY=60 COCAINE_PICK_LOG="$dir/requests" \
          PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch "$arch" --sysroot "$root" \
          "$root/usr/bin/python2.5" -c "$(cat "$here/guest/panel-wait.py")" > "$dir/app.log" 2>&1 &
        app=$!
        helper=
        for tick in $(seq 1 120); do
          sleep 0.25
          helper=$(pgrep -f -- "--pick --session cocaine\.session\.$app\." 2>/dev/null | head -1)
          [ -n "$helper" ] && [ -s "$dir/requests" ] && break
          kill -0 $app 2>/dev/null || break
        done
        waiting=no
        [ -n "$helper" ] && [ "$(grep -c '^request' "$dir/requests" 2>/dev/null)" = 1 ] && kill -0 $app 2>/dev/null && waiting=yes
        gone=no
        {  # (the shell's own remark about the ended guest goes nowhere)
          kill $app
          for tick in $(seq 1 16); do
            sleep 0.25
            if ! kill -0 $app && ! kill -0 ${helper:-$app}; then
              gone=yes
              break
            fi
          done
          kill -9 $app $helper
          wait $app
        } 2>/dev/null
        if [ $left = yes ] && [ $waiting = yes ] && [ $gone = yes ]; then
          echo "ok    $arch a guest that ends takes its file picker along"
          pass=$((pass + 1))
        else
          echo "FAIL  $arch a guest ending during a pick (its own exit: $left, status $status; ended from outside with the picker up: $waiting; both gone within 4 s: $gone)"
          drop_noise "$dir/app.log"
          cat "$dir/exit.log" "$dir/app.log"
          fail=$((fail + 1))
        fi
        rm -rf "$dir"
        ) >"$out" 2>&1 &
        started

        # A Carbon file dialog (Navigation Services, which Leopard builds on
        # AppKit's panels) is answered "cancelled" without asking the picker.
        throttle; next_out
        (
        dir=$(cd "$(mktemp -d /tmp/cocaine-panel-test.XXXXXX)" && pwd -P)
        actual=$(COCAINE_PICK_LOG="$dir/requests" "$cocaine" --arch "$arch" --sysroot "$root" \
          "$root/System/Library/Frameworks/Python.framework/Versions/2.5/Resources/Python.app/Contents/MacOS/Python" \
          "$here/guest/nav.py" 2>"$dir/app.log")
        if [ "$actual" = "Carbon file dialog cancelled" ] && [ ! -s "$dir/requests" ]; then
          echo "ok    $arch Carbon file dialog answers cancelled"
          pass=$((pass + 1))
        else
          echo "FAIL  $arch Carbon file dialog: $actual"
          drop_noise "$dir/app.log"
          cat "$dir/app.log"
          fail=$((fail + 1))
        fi
        rm -rf "$dir"
        ) >"$out" 2>&1 &
        started
      fi
      if [ "$arch" = ppc ]; then
        if [ "$version" = 10.5.6 ] && [ -f "$root/usr/bin/python2.5" ]; then
          for modes in '1280 1024 800 600 16' '800 600 1024 768 32' \
                       '1280 1024 640 480 16' '800 600 640 480 32'; do
            throttle; next_out
            (
            mode_work=$(mktemp -d /tmp/cocaine-mode-test.XXXXXX)
            set -- $modes
            original_w=$1 original_h=$2 mode_w=$3 mode_h=$4 mode_bits=$5
            first=$mode_work/switched.raw
            second=$mode_work/restored.raw
            log=$mode_work/app.log
            actual=$(COCAINE_DISPLAY="${original_w}x${original_h}" \
              COCAINE_SCRIPT="wait 20; shot $first; wait 20; shot $second" \
              PYTHONDONTWRITEBYTECODE=1 "$cocaine" --arch ppc --sysroot "$root" \
              "$root/usr/bin/python2.5" -c "$(cat "$here/guest/display-mode.py")" \
              "$mode_w" "$mode_h" "$mode_bits" "$original_w" "$original_h" 2>"$log")
            status=$?
            if [ "$status" -eq 0 ] && [ "$actual" = "display mode switch ok" ] &&
              [ -s "$first" ] && [ -s "$second" ] &&
              python3 -c 'import sys; paths = sys.argv[1:3]; sizes = [int(n) for n in sys.argv[3:]]; data = [open(p, "rb").read() for p in paths]; sys.exit(0 if all(len(d) == n and len({d[i:i+4] for i in range(0, len(d), 64)}) > 3 for d, n in zip(data, sizes)) else 1)' \
                "$first" "$second" "$((mode_w * mode_h * 4))" "$((original_w * original_h * 4))"; then
              echo "ok    ppc display mode ${original_w}x${original_h} to ${mode_w}x${mode_h} and restore"
              pass=$((pass + 1))
            else
              echo "FAIL  ppc display mode ${original_w}x${original_h} to ${mode_w}x${mode_h} and restore: $actual"
              drop_noise "$log"
              cat "$log"
              fail=$((fail + 1))
            fi
            rm -rf "$mode_work"
            ) >"$out" 2>&1 &
            started
          done
        fi

        # Exercise an explicit large display, not just Leopard's native size:
        # a partial or missing CoreGraphics patch used to produce a black screen.
        throttle; next_out
        (
        display_work=$(mktemp -d /tmp/cocaine-display-test.XXXXXX)
        frame=$display_work/frame.raw
        COCAINE_DISPLAY=2560x1600 \
          COCAINE_SCRIPT="wait 15; shot $frame; wait 5; shot $frame; wait 5; shot $frame" \
          "$cocaine" -vv --arch ppc --sysroot "$root" \
          "$root/Applications/Calculator.app" > "$display_work/app.log" 2>&1 &
        display_app=$!
        session_log="$(getconf DARWIN_USER_TEMP_DIR)cocaine-session-$display_app.log"
        display_ok=no
        for second in $(seq 1 45); do
          sleep 1
          if [ -s "$frame" ] && grep -q 'the login window has the session ready' "$session_log" 2>/dev/null &&
            python3 -c 'import sys; p = open(sys.argv[1], "rb").read(); sys.exit(0 if len(p) == 2560*1600*4 and len({p[i:i+4] for i in range(0, len(p), 64)}) > 16 else 1)' "$frame"; then
            display_ok=yes
            break
          fi
          kill -0 "$display_app" 2>/dev/null || break
        done
        kill "$display_app" 2>/dev/null
        wait "$display_app" 2>/dev/null
        if [ "$display_ok" = yes ] && ! grep -q "display copier stopped" "$session_log"; then
          echo "ok    ppc Calculator.app draws a full-size desktop"
          pass=$((pass + 1))
        else
          echo "FAIL  ppc Calculator.app did not draw a full-size desktop"
          fail=$((fail + 1))
        fi
        rm -f "$frame" "$display_work/app.log"
        rmdir "$display_work"
        ) >"$out" 2>&1 &
        started
      fi
    else
      # Without them the Intel half gets as far as one can: all of AppKit
      # loaded and, with Apple's security and Launch Services daemons behind
      # it, registered as a running app. What stops it is the next thing it
      # asks for, a connection to the window server.
      throttle; next_out
      (
      if "$cocaine" --arch $arch --sysroot "$root" --max-insns 8000000000 \
        "$root/Applications/Calculator.app" 2>&1 | grep -q "connection to the WindowServer"; then
        echo "ok    $arch Calculator.app reaches the window server (no keys for windows)"
        pass=$((pass + 1))
      else
        echo "FAIL  $arch Calculator.app does not reach the window server"
        fail=$((fail + 1))
      fi
      ) >"$out" 2>&1 &
      started
    fi
    # zsh waits for its children with a SIGCHLD handler and sigsuspend.
    real $arch "zsh 42 sub" /bin/zsh -f -c 'print zsh $(( 6 * 7 )) $(/bin/echo sub)'
    # Threads: Leopard's Python, four threads sharing a lock.
    real $arch "python threads total 20000" \
      /System/Library/Frameworks/Python.framework/Versions/2.5/Resources/Python.app/Contents/MacOS/Python \
      "$here/guest/threads.py"
    # ... and forking from one of several threads.
    real $arch "fork from threads: [7, 0, 9]" \
      /System/Library/Frameworks/Python.framework/Versions/2.5/Resources/Python.app/Contents/MacOS/Python \
      "$here/guest/forkthr.py"
  done
  # Threads again, through pthreads directly: atomic instructions and mutexes.
  throttle; next_out
  (
  if [ -f "$here/bin-dynamic/i386/t_threads" ]; then
    actual=$("$cocaine" --sysroot "$root" "$here/bin-dynamic/i386/t_threads" 2>/dev/null)
    if [ "$actual" = "atomic 120000 locked 120000 joined 10" ]; then
      echo "ok    i386/t_threads"
      pass=$((pass + 1))
    else
      echo "FAIL  i386/t_threads: $actual"
      fail=$((fail + 1))
    fi
  fi
  ) >"$out" 2>&1 &
  started
  # Mach messages between two processes: port rights, out-of-line memory, the
  # session's stand-in for launchd, and a notice from the kernel.
  throttle; next_out
  (
  if [ -f "$here/bin-dynamic/i386/t_ipc" ]; then
    actual=$("$cocaine" --sysroot "$root" "$here/bin-dynamic/i386/t_ipc" 2>/dev/null)
    if [ "$actual" = "$(cat "$here/guest/t_ipc.expected")" ]; then
      echo "ok    i386/t_ipc"
      pass=$((pass + 1))
    else
      printf 'FAIL  i386/t_ipc:\n%s\n' "$actual"
      fail=$((fail + 1))
    fi
  fi
  ) >"$out" 2>&1 &
  started
  real ppc "Power Macintosh" /usr/bin/uname -m
  real i386 "i386" /usr/bin/uname -m
else
  echo "skip  real Mac OS X programs: no system root (see tools/import-sysroot.sh)" > "$results/9999"
fi

wait
for f in "$results"/*; do
  [ -f "$f" ] && cat "$f"
done
pass=$(cat "$results"/* 2>/dev/null | grep -c '^ok    ')
fail=$(cat "$results"/* 2>/dev/null | grep -c '^FAIL  ')
skip=$(cat "$results"/* 2>/dev/null | grep -c '^skip  ')
echo "$pass passed, $fail failed, $skip skipped"
[ "$fail" -eq 0 ] && [ "$pass" -gt 0 ]
