import Foundation
import Darwin

// Standalone tests for NowPlayingMonitor: JSON parsing, authoritative snapshot convergence,
// single in-flight snapshot & timeout, pipe EOF recovery, generation isolation, and clean stop().

private func fail(_ message: String, file: StaticString = #file, line: UInt = #line) -> Never {
    fputs("FAIL (\(file):\(line)): \(message)\n", stderr)
    exit(1)
}

private func expect(_ condition: @autoclosure () -> Bool, _ message: String,
                    file: StaticString = #file, line: UInt = #line) {
    if !condition() { fail(message, file: file, line: line) }
}

private func waitUntil(timeout: TimeInterval, poll: TimeInterval = 0.01, _ condition: () -> Bool) -> Bool {
    let deadline = Date().addingTimeInterval(timeout)
    while Date() < deadline {
        if condition() { return true }
        Thread.sleep(forTimeInterval: poll)
    }
    return condition()
}

private func processAlive(_ pid: pid_t) -> Bool {
    guard pid > 0 else { return false }
    if kill(pid, 0) == 0 { return true }
    return errno == EPERM
}

private func readPID(_ url: URL) -> pid_t? {
    guard let s = try? String(contentsOf: url, encoding: .utf8)
        .trimmingCharacters(in: .whitespacesAndNewlines),
          let v = Int32(s), v > 0 else { return nil }
    return pid_t(v)
}

private func pythonProcess(_ code: String, env: [String: String] = [:]) -> Process {
    let proc = Process()
    if FileManager.default.isExecutableFile(atPath: "/usr/bin/python3") {
        proc.executableURL = URL(fileURLWithPath: "/usr/bin/python3")
        proc.arguments = ["-u", "-c", code]
    } else {
        proc.executableURL = URL(fileURLWithPath: "/usr/bin/env")
        proc.arguments = ["python3", "-u", "-c", code]
    }
    if !env.isEmpty {
        var merged = ProcessInfo.processInfo.environment
        for (k, v) in env { merged[k] = v }
        proc.environment = merged
    }
    proc.standardError = FileHandle.nullDevice
    return proc
}

private func trueProcess() -> Process {
    let proc = Process()
    proc.executableURL = URL(fileURLWithPath: "/usr/bin/true")
    proc.standardError = FileHandle.nullDevice
    return proc
}

private final class LockedCounter {
    private let lock = NSLock()
    private var value = 0
    private var active = 0
    private var maxActive = 0

    func increment() -> Int {
        lock.lock(); defer { lock.unlock() }
        value += 1
        return value
    }

    var count: Int {
        lock.lock(); defer { lock.unlock() }
        return value
    }

    func enter() {
        lock.lock(); defer { lock.unlock() }
        value += 1
        active += 1
        if active > maxActive { maxActive = active }
    }

    func leave() {
        lock.lock(); defer { lock.unlock() }
        active -= 1
    }

    var peakActive: Int {
        lock.lock(); defer { lock.unlock() }
        return maxActive
    }
}

private let tempDir = FileManager.default.temporaryDirectory
    .appendingPathComponent("kurocat-nowplaying-test-\(getpid())")
try! FileManager.default.createDirectory(at: tempDir, withIntermediateDirectories: true)
defer { try? FileManager.default.removeItem(at: tempDir) }

private let ownBundle = "com.chanke.kurocat"

// MARK: 1. Production config & JSON parsing

do {
    let prod = NowPlayingMonitor.Config.production
    expect(prod.snapshotInterval >= 3.0 && prod.snapshotInterval <= 5.0,
           "Production snapshotInterval must be 3-5s, got \(prod.snapshotInterval)")
    expect(prod.snapshotTimeout > 0 && prod.snapshotTimeout <= 10.0,
           "Production snapshotTimeout must be finite, got \(prod.snapshotTimeout)")

    // stream --no-diff envelope parsing
    expect(NowPlayingMonitor.parseStreamLine(
        Data(#"{"type":"data","diff":false,"payload":{"playing":true,"playbackRate":1,"bundleIdentifier":"com.google.Chrome"}}"#.utf8),
        ownBundleID: ownBundle) == true, "stream playing=true rate=1 should be true")
    expect(NowPlayingMonitor.parseStreamLine(
        Data(#"{"type":"data","diff":false,"payload":{"playing":true,"bundleIdentifier":"com.spotify.client"}}"#.utf8),
        ownBundleID: ownBundle) == true, "stream playing=true without rate should be true")
    expect(NowPlayingMonitor.parseStreamLine(
        Data(#"{"type":"data","diff":false,"payload":{"playing":true,"playbackRate":0,"bundleIdentifier":"com.apple.Safari"}}"#.utf8),
        ownBundleID: ownBundle) == false, "stream rate=0 should be false")
    expect(NowPlayingMonitor.parseStreamLine(
        Data(#"{"type":"data","diff":false,"payload":{"playing":false,"playbackRate":1}}"#.utf8),
        ownBundleID: ownBundle) == false, "stream playing=false should be false")
    expect(NowPlayingMonitor.parseStreamLine(
        Data(#"{"type":"data","diff":false,"payload":{}}"#.utf8),
        ownBundleID: ownBundle) == false, "stream empty payload should be false")
    expect(NowPlayingMonitor.parseStreamLine(
        Data(#"{"type":"data","diff":false,"payload":null}"#.utf8),
        ownBundleID: ownBundle) == false, "stream null payload should be false")
    expect(NowPlayingMonitor.parseStreamLine(
        Data(#"{"type":"data","diff":false}"#.utf8),
        ownBundleID: ownBundle) == false, "stream missing payload should be false")
    expect(NowPlayingMonitor.parseStreamLine(
        Data(#"{"type":"data","diff":false,"payload":{"playing":true,"bundleIdentifier":"COM.CHANKE.KUROCAT"}}"#.utf8),
        ownBundleID: ownBundle) == false, "stream own bundleIdentifier should be false")
    expect(NowPlayingMonitor.parseStreamLine(
        Data(#"{"type":"data","diff":false,"payload":{"playing":true,"parentApplicationBundleIdentifier":"com.chanke.kurocat"}}"#.utf8),
        ownBundleID: ownBundle) == false, "stream own parentApplicationBundleIdentifier should be false")
    expect(NowPlayingMonitor.parseStreamLine(Data("not-json".utf8), ownBundleID: ownBundle) == nil,
           "invalid stream JSON must return nil")
    expect(NowPlayingMonitor.parseStreamLine(Data(), ownBundleID: ownBundle) == nil,
           "empty stream line must return nil")

    // get direct JSON payload parsing
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("{\"playing\":true,\"playbackRate\":1.0,\"bundleIdentifier\":\"com.google.Chrome\"}\n".utf8),
        ownBundleID: ownBundle) == true, "snapshot direct payload playing=true should be true")
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("{\"playing\":true,\"bundleIdentifier\":\"com.spotify.client\"}\n".utf8),
        ownBundleID: ownBundle) == true, "snapshot direct payload without rate should be true")
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("{\"playing\":true,\"playbackRate\":0,\"bundleIdentifier\":\"com.apple.Safari\"}\n".utf8),
        ownBundleID: ownBundle) == false, "snapshot rate=0 should be false")
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("{\"playing\":false,\"bundleIdentifier\":\"com.google.Chrome\"}\n".utf8),
        ownBundleID: ownBundle) == false, "snapshot playing=false should be false")
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("{}\n".utf8), ownBundleID: ownBundle) == false, "snapshot empty object should be false")
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("null\n".utf8), ownBundleID: ownBundle) == false, "snapshot literal null should be false")
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("  null  \n".utf8), ownBundleID: ownBundle) == false, "snapshot padded null should be false")
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("{\"playing\":true,\"bundleIdentifier\":\"com.chanke.kurocat\"}\n".utf8),
        ownBundleID: ownBundle) == false, "snapshot own app should be false")
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("{\"playing\":true,\"parentApplicationBundleIdentifier\":\"COM.CHANKE.KUROCAT\"}\n".utf8),
        ownBundleID: ownBundle) == false, "snapshot own parent app should be false")
    expect(NowPlayingMonitor.parseSnapshotOutput(
        Data("{\"type\":\"data\",\"payload\":{\"playing\":true}}\n".utf8),
        ownBundleID: ownBundle) == false, "snapshot must parse direct payload, not stream envelope")
    expect(NowPlayingMonitor.parseSnapshotOutput(Data(), ownBundleID: ownBundle) == nil,
           "empty snapshot output must be inconclusive (nil)")
    expect(NowPlayingMonitor.parseSnapshotOutput(Data("   \n".utf8), ownBundleID: ownBundle) == nil,
           "whitespace snapshot output must be inconclusive (nil)")
    expect(NowPlayingMonitor.parseSnapshotOutput(Data("{\"playing\":tr".utf8), ownBundleID: ownBundle) == nil,
           "truncated snapshot output must be inconclusive (nil)")
    expect(NowPlayingMonitor.parseSnapshotOutput(Data("[]\n".utf8), ownBundleID: ownBundle) == nil,
           "array snapshot output must be inconclusive (nil)")

    print("PASS [1/6]: JSON parsing & production config")
}

// MARK: 2. Long track playing (silent stream) + authoritative snapshot keeps playing=true

do {
    let snapCount = LockedCounter()
    let config = NowPlayingMonitor.Config(
        ownBundleID: ownBundle,
        snapshotInterval: 0.15,
        snapshotTimeout: 1.0,
        selfTestTimeout: 2.0,
        initialRetryDelay: 0.1,
        terminateGracePeriod: 0.2,
        makeSelfTestProcess: { trueProcess() },
        makeStreamProcess: {
            pythonProcess("""
            import json, time
            print(json.dumps({"type":"data","diff":False,"payload":{"playing":True,"playbackRate":1,"bundleIdentifier":"com.google.Chrome"}}), flush=True)
            time.sleep(30)
            """)
        },
        makeSnapshotProcess: {
            _ = snapCount.increment()
            return pythonProcess("""
            import json
            print(json.dumps({"playing":True,"playbackRate":1,"bundleIdentifier":"com.google.Chrome"}), flush=True)
            """)
        }
    )

    let monitor = NowPlayingMonitor(config: config)
    monitor.start()
    expect(waitUntil(timeout: 2.0) { monitor.isPlaying }, "stream should set isPlaying=true")
    expect(waitUntil(timeout: 2.0) { snapCount.count >= 3 }, "snapshot should run periodically while playing")
    expect(monitor.isPlaying, "long track with silent stream and snapshot playing=true must stay true")
    monitor.stop()
    expect(!monitor.isPlaying, "stop() must clear isPlaying immediately")

    // Low-latency short JSON line delivery (regression for FileHandle.read(upToCount: 65536) stall):
    // a tiny ~45-byte stop line must flip isPlaying -> false immediately without waiting for snapshot/EOF.
    let stopTrigger = tempDir.appendingPathComponent("short-stop-trigger")
    let shortLineMonitor = NowPlayingMonitor(config: NowPlayingMonitor.Config(
        ownBundleID: ownBundle,
        snapshotInterval: 10.0,
        snapshotTimeout: 1.0,
        selfTestTimeout: 2.0,
        initialRetryDelay: 0.1,
        terminateGracePeriod: 0.2,
        makeSelfTestProcess: { trueProcess() },
        makeStreamProcess: {
            pythonProcess("""
            import json, os, time
            print(json.dumps({"type":"data","diff":False,"payload":{"playing":True,"playbackRate":1}}), flush=True)
            trigger = os.environ["STOP_TRIGGER"]
            for _ in range(300):
                if os.path.exists(trigger):
                    print('{"type":"data","diff":false,"payload":{}}', flush=True)
                    break
                time.sleep(0.01)
            time.sleep(30)
            """, env: ["STOP_TRIGGER": stopTrigger.path])
        },
        makeSnapshotProcess: { nil }
    ))
    shortLineMonitor.start()
    expect(waitUntil(timeout: 2.0) { shortLineMonitor.isPlaying }, "short-line stream should enter playing=true")
    try! "stop".write(to: stopTrigger, atomically: true, encoding: .utf8)
    expect(waitUntil(timeout: 1.0) { !shortLineMonitor.isPlaying },
           "tiny stop JSON line must clear isPlaying immediately without stalling for 64KB/EOF")
    shortLineMonitor.stop()
    print("PASS [2/6]: Long track silent stream keeps headphones on (snapshots=\(snapCount.count)) & short-line low-latency stop")
}

// MARK: 3. Stale stream misses stop -> snapshot converges to false (null / {} / playing=false) & stream still works afterward

do {
    for (label, snapshotPayload) in [
        ("null", "null"),
        ("empty-object", "{}"),
        ("playing-false", #"{"playing":false,"bundleIdentifier":"com.google.Chrome"}"#),
    ] {
        let snapCount = LockedCounter()
        let resumeTrigger = tempDir.appendingPathComponent("resume-\(label)")
        let config = NowPlayingMonitor.Config(
            ownBundleID: ownBundle,
            snapshotInterval: 0.18,
            snapshotTimeout: 2.0,
            selfTestTimeout: 2.0,
            initialRetryDelay: 0.1,
            terminateGracePeriod: 0.2,
            makeSelfTestProcess: { trueProcess() },
            makeStreamProcess: {
                pythonProcess("""
                import json, os, time
                print(json.dumps({"type":"data","diff":False,"payload":{"playing":True,"playbackRate":1,"bundleIdentifier":"com.google.Chrome"}}), flush=True)
                trigger = os.environ["RESUME_TRIGGER"]
                for _ in range(300):
                    if os.path.exists(trigger):
                        print(json.dumps({"type":"data","diff":False,"payload":{"playing":True,"playbackRate":1,"title":"Next","bundleIdentifier":"com.google.Chrome"}}), flush=True)
                        break
                    time.sleep(0.02)
                time.sleep(30)
                """, env: ["RESUME_TRIGGER": resumeTrigger.path])
            },
            makeSnapshotProcess: {
                _ = snapCount.increment()
                if FileManager.default.fileExists(atPath: resumeTrigger.path) {
                    return pythonProcess(#"print('{"playing":true,"playbackRate":1}', flush=True)"#)
                }
                return pythonProcess("print(\(String(reflecting: snapshotPayload)), flush=True)")
            }
        )

        let monitor = NowPlayingMonitor(config: config)
        monitor.start()
        expect(waitUntil(timeout: 2.0) { monitor.isPlaying }, "\(label): initial stream playing=true")
        expect(waitUntil(timeout: 2.0) { !monitor.isPlaying }, "\(label): snapshot must reconcile stale true -> false")
        let countAfterStop = snapCount.count
        Thread.sleep(forTimeInterval: 0.35)
        expect(snapCount.count == countAfterStop, "\(label): no periodic snapshots should run while not playing")

        // Stream stays alive for low-latency next play event
        try! "go".write(to: resumeTrigger, atomically: true, encoding: .utf8)
        expect(waitUntil(timeout: 2.0) { monitor.isPlaying }, "\(label): stream should still deliver subsequent playing=true")
        monitor.stop()
    }

    // Inconclusive / timed-out snapshot must NOT falsely clear playing, must kill hung snapshot, and next valid null still converges
    let hungPIDFile = tempDir.appendingPathComponent("hung-snap.pid")
    let snapAttempt = LockedCounter()
    let config = NowPlayingMonitor.Config(
        ownBundleID: ownBundle,
        snapshotInterval: 0.15,
        snapshotTimeout: 0.25,
        selfTestTimeout: 2.0,
        initialRetryDelay: 0.1,
        terminateGracePeriod: 0.15,
        makeSelfTestProcess: { trueProcess() },
        makeStreamProcess: {
            pythonProcess("""
            import json, time
            print(json.dumps({"type":"data","diff":False,"payload":{"playing":True,"playbackRate":1}}), flush=True)
            time.sleep(30)
            """)
        },
        makeSnapshotProcess: {
            let n = snapAttempt.increment()
            if n == 1 {
                // Hang forever (tests finite timeout + termination)
                return pythonProcess("""
                import os, time
                open(os.environ["PID_FILE"], "w").write(str(os.getpid()))
                time.sleep(30)
                """, env: ["PID_FILE": hungPIDFile.path])
            } else if n == 2 {
                // Non-zero exit (inconclusive)
                return pythonProcess("import sys; sys.exit(1)")
            } else {
                return pythonProcess("print('null', flush=True)")
            }
        }
    )
    let monitor = NowPlayingMonitor(config: config)
    monitor.start()
    expect(waitUntil(timeout: 2.0) { monitor.isPlaying }, "timeout test: initial playing=true")
    expect(waitUntil(timeout: 2.0) { readPID(hungPIDFile) != nil }, "hung snapshot should start")
    let hungPID = readPID(hungPIDFile)!
    expect(waitUntil(timeout: 2.0) { !processAlive(hungPID) }, "hung snapshot must be terminated after timeout")
    expect(waitUntil(timeout: 2.0) { !monitor.isPlaying }, "third snapshot returning null must still converge to false")
    expect(snapAttempt.count >= 3, "should have retried after timeout and error")
    monitor.stop()
    print("PASS [3/6]: Stale stream convergence (null, {}, playing=false, timeout & retry)")
}

// MARK: 4. Single in-flight snapshot & newer stream frame beats stale in-flight snapshot

do {
    let snapConcurrency = LockedCounter()
    let snapStarted = tempDir.appendingPathComponent("snap-started")
    let streamSecond = tempDir.appendingPathComponent("stream-second")
    let config = NowPlayingMonitor.Config(
        ownBundleID: ownBundle,
        snapshotInterval: 0.15,
        snapshotTimeout: 2.0,
        selfTestTimeout: 2.0,
        initialRetryDelay: 0.1,
        terminateGracePeriod: 0.2,
        makeSelfTestProcess: { trueProcess() },
        makeStreamProcess: {
            pythonProcess("""
            import json, os, time
            print(json.dumps({"type":"data","diff":False,"payload":{"playing":True,"playbackRate":1,"title":"A"}}), flush=True)
            started = os.environ["SNAP_STARTED"]
            for _ in range(300):
                if os.path.exists(started):
                    time.sleep(0.05)
                    print(json.dumps({"type":"data","diff":False,"payload":{"playing":True,"playbackRate":1,"title":"B"}}), flush=True)
                    open(os.environ["STREAM_SECOND"], "w").write("1")
                    break
                time.sleep(0.01)
            time.sleep(30)
            """, env: ["SNAP_STARTED": snapStarted.path, "STREAM_SECOND": streamSecond.path])
        },
        makeSnapshotProcess: {
            snapConcurrency.enter()
            let idx = snapConcurrency.count
            let proc = pythonProcess("""
            import os, time
            if os.environ["IDX"] == "1":
                open(os.environ["SNAP_STARTED"], "w").write("1")
                time.sleep(0.30)
                print("null", flush=True)
            else:
                print('{"playing":true,"playbackRate":1}', flush=True)
            """, env: ["IDX": "\(idx)", "SNAP_STARTED": snapStarted.path])
            proc.terminationHandler = { _ in snapConcurrency.leave() }
            return proc
        }
    )

    let monitor = NowPlayingMonitor(config: config)
    monitor.start()
    expect(waitUntil(timeout: 2.0) { FileManager.default.fileExists(atPath: streamSecond.path) },
           "second stream frame should emit while snapshot #1 is in flight")
    Thread.sleep(forTimeInterval: 0.45)
    expect(monitor.isPlaying, "stale in-flight snapshot returning null must not clobber newer stream playing=true")
    expect(snapConcurrency.peakActive == 1, "at most one snapshot may be in flight (peak=\(snapConcurrency.peakActive))")
    monitor.stop()
    print("PASS [4/6]: Single in-flight snapshot & newer stream frame isolation")
}

// MARK: 5. Pipe EOF (process still alive!) -> immediate reset, termination, generation isolation, backoff restart

do {
    let streamCount = LockedCounter()
    let eofPIDFile = tempDir.appendingPathComponent("eof-stream.pid")
    let eofClosedFlag = tempDir.appendingPathComponent("eof-closed")
    let oldSnapStarted = tempDir.appendingPathComponent("old-snap-started")
    let snapRunCount = LockedCounter()

    let config = NowPlayingMonitor.Config(
        ownBundleID: ownBundle,
        snapshotInterval: 0.12,
        snapshotTimeout: 2.0,
        selfTestTimeout: 2.0,
        initialRetryDelay: 0.25,
        terminateGracePeriod: 0.15,
        makeSelfTestProcess: { trueProcess() },
        makeStreamProcess: {
            let n = streamCount.increment()
            if n == 1 {
                // Gen 1: emit playing=true, wait for snapshot to start, then close stdout WITHOUT exiting!
                return pythonProcess("""
                import json, os, time
                open(os.environ["PID_FILE"], "w").write(str(os.getpid()))
                print(json.dumps({"type":"data","diff":False,"payload":{"playing":True,"playbackRate":1}}), flush=True)
                for _ in range(300):
                    if os.path.exists(os.environ["SNAP_STARTED"]):
                        break
                    time.sleep(0.01)
                os.close(1)
                open(os.environ["EOF_CLOSED"], "w").write("1")
                time.sleep(30)
                """, env: [
                    "PID_FILE": eofPIDFile.path,
                    "SNAP_STARTED": oldSnapStarted.path,
                    "EOF_CLOSED": eofClosedFlag.path,
                ])
            } else {
                // Gen 2: healthy stream emitting playing=false initially (tests old Gen 1 snapshot can't flip it true)
                return pythonProcess("""
                import json, time
                print(json.dumps({"type":"data","diff":False,"payload":{"playing":False}}), flush=True)
                time.sleep(30)
                """)
            }
        },
        makeSnapshotProcess: {
            _ = snapRunCount.increment()
            return pythonProcess("""
            import os, time
            open(os.environ["SNAP_STARTED"], "w").write("1")
            time.sleep(0.35)
            print('{"playing":true,"playbackRate":1}', flush=True)
            """, env: ["SNAP_STARTED": oldSnapStarted.path])
        }
    )

    let monitor = NowPlayingMonitor(config: config)
    monitor.start()
    expect(waitUntil(timeout: 2.0) { monitor.isPlaying }, "EOF test: Gen 1 should enter playing=true")
    expect(waitUntil(timeout: 2.0) { FileManager.default.fileExists(atPath: eofClosedFlag.path) },
           "EOF test: Gen 1 should close stdout while still alive")
    expect(waitUntil(timeout: 1.0) { !monitor.isPlaying },
           "EOF test: pipe EOF must immediately clear isPlaying to false")
    let eofPID = readPID(eofPIDFile)!
    expect(waitUntil(timeout: 2.0) { !processAlive(eofPID) },
           "EOF test: abnormal stream process must be terminated after pipe EOF")
    expect(waitUntil(timeout: 2.0) { streamCount.count >= 2 },
           "EOF test: monitor must restart stream with backoff after pipe EOF")
    Thread.sleep(forTimeInterval: 0.45)
    expect(!monitor.isPlaying, "EOF test: old generation snapshot must not override new generation state")
    monitor.stop()

    // Controlled backoff check on rapid silent EOFs (no tight loop)
    let crashCount = LockedCounter()
    let backoffMonitor = NowPlayingMonitor(config: NowPlayingMonitor.Config(
        ownBundleID: ownBundle,
        snapshotInterval: 1.0,
        snapshotTimeout: 1.0,
        selfTestTimeout: 2.0,
        initialRetryDelay: 0.15,
        terminateGracePeriod: 0.1,
        makeSelfTestProcess: { trueProcess() },
        makeStreamProcess: {
            _ = crashCount.increment()
            return pythonProcess("import sys; sys.exit(0)")
        },
        makeSnapshotProcess: { nil }
    ))
    backoffMonitor.start()
    Thread.sleep(forTimeInterval: 0.70)
    backoffMonitor.stop()
    expect(crashCount.count >= 2 && crashCount.count <= 4,
           "backoff must prevent tight restart loop (launches=\(crashCount.count))")
    print("PASS [5/6]: Pipe EOF immediate reset, termination, generation isolation & backoff (launches=\(crashCount.count))")
}

// MARK: 6. stop() cleans up stream + in-flight snapshot (including SIGTERM-ignoring process) with zero zombies

do {
    let streamPIDFile = tempDir.appendingPathComponent("stop-stream.pid")
    let snapPIDFile = tempDir.appendingPathComponent("stop-snap.pid")

    let config = NowPlayingMonitor.Config(
        ownBundleID: ownBundle,
        snapshotInterval: 0.10,
        snapshotTimeout: 5.0,
        selfTestTimeout: 2.0,
        initialRetryDelay: 0.1,
        terminateGracePeriod: 0.20,
        makeSelfTestProcess: { trueProcess() },
        makeStreamProcess: {
            pythonProcess("""
            import json, os, time
            open(os.environ["PID_FILE"], "w").write(str(os.getpid()))
            print(json.dumps({"type":"data","diff":False,"payload":{"playing":True,"playbackRate":1}}), flush=True)
            time.sleep(60)
            """, env: ["PID_FILE": streamPIDFile.path])
        },
        makeSnapshotProcess: {
            // Ignore SIGTERM to verify SIGKILL fallback also works cleanly!
            pythonProcess("""
            import os, signal, time
            signal.signal(signal.SIGTERM, signal.SIG_IGN)
            open(os.environ["PID_FILE"], "w").write(str(os.getpid()))
            time.sleep(60)
            """, env: ["PID_FILE": snapPIDFile.path])
        }
    )

    let monitor = NowPlayingMonitor(config: config)
    monitor.start()
    expect(waitUntil(timeout: 2.0) { monitor.isPlaying }, "stop test: stream playing=true")
    expect(waitUntil(timeout: 2.0) { readPID(snapPIDFile) != nil }, "stop test: snapshot in flight")
    let streamPID = readPID(streamPIDFile)!
    let snapPID = readPID(snapPIDFile)!
    expect(processAlive(streamPID) && processAlive(snapPID), "both processes should be running before stop()")

    monitor.stop()
    expect(!monitor.isPlaying, "stop() must immediately clear isPlaying")
    expect(waitUntil(timeout: 2.0) { !processAlive(streamPID) }, "stop() must terminate stream process")
    expect(waitUntil(timeout: 2.0) { !processAlive(snapPID) }, "stop() must terminate in-flight snapshot (with SIGKILL fallback)")
    print("PASS [6/6]: stop() cleans up stream and in-flight snapshot with no lingering processes")
}

print("ALL NOW PLAYING MONITOR TESTS PASSED")
