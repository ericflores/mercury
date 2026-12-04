package integration

import (
	"bufio"
	"context"
	"encoding/binary"
	"fmt"
	"math"
	"math/rand/v2"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"testing"
	"time"
)

// TestScanBench is a bench, not a test: one trial of a caller reaching a
// gateway whose host scans, with the real binary on both ends.  It is skipped
// unless MERCURY_SCAN_BENCH=1, and utils/scan_bench.sh runs it over a grid of
// settings and phases and tabulates the results.
//
// It extends TestScanningHostIsHeldByAnArrivingCall (one fixed schedule, a
// clean channel, the host never talks to the TNC on a hop) to what a gateway
// operator chooses and what the air adds:
//
//   - the stay on the gateway's channel (Trimode: 4 s for VARA, ARDOP and
//     PACTOR; W7OWO set 15 s for Mercury, 2026-11-23), its deaf start (0.5 s
//     while the radio retunes, #527), and the time spent on the other entries
//     of the scan list;
//   - how long a PENDING holds the host (BPQ32 gives up after 60 s; what
//     Trimode does is not documented);
//   - whether the host sends LISTEN OFF as it leaves and LISTEN ON as it
//     comes back (BPQ32 does; whether Trimode does is not known, #527);
//   - white noise on both directions at a set SNR;
//   - the caller's settings (RETRIES, call_mfsk500, any [arq] line).
//
// The gateway hears the caller only while its host is on the channel and
// past the deaf start, or held; the caller hears the gateway only while the
// gateway's radio is on the channel (a reply keyed while the host is away goes
// out on another frequency).  The rest of the time each side hears noise.
//
// Environment (seconds unless said):
//
//	MERCURY_SCAN_DWELL_S    stay on the gateway's channel per visit, deaf start included (4)
//	MERCURY_SCAN_DEAF_S     deaf start of each stay (0.5)
//	MERCURY_SCAN_OTHER_S    rest of the cycle, on other entries (= dwell: two channels)
//	MERCURY_SCAN_PHASE_S    where in the cycle the CONNECT falls (default: from the seed)
//	MERCURY_SCAN_HOLD_S     how long one PENDING holds the host (60)
//	MERCURY_SCAN_HOP_CMDS   1: LISTEN OFF when the host leaves, LISTEN ON when it is back (0)
//	MERCURY_SCAN_SNR_DB     white noise, SNR in 3 kHz against MERCURY_SCAN_REF_RMS; "" clean
//	MERCURY_SCAN_SNR_REV_DB the gateway-to-caller direction's SNR (= MERCURY_SCAN_SNR_DB)
//	MERCURY_SCAN_REF_RMS    the reference signal RMS, s32 units (scanRefRMS)
//	MERCURY_SCAN_GAIN       gain on both stations' audio, so that the noise has headroom (0.1)
//	MERCURY_SCAN_GW_ENV     environment for the gateway alone, space separated
//	                        (e.g. "MERCURY_KNOWN_BITS=1 MERCURY_OSD=1")
//	MERCURY_SCAN_SEED       noise and phase seed (1)
//	MERCURY_SCAN_LIMIT_S    how long the caller may try (330: call_max_s's 300 and the last CALL)
//	MERCURY_SCAN_RETRIES    RETRIES sent to the caller ("" sends none)
//	MERCURY_SCAN_CALLER_INI the caller's ini, "\n" for a newline ("" none)
//	MERCURY_SCAN_OUT        file the result line is appended to
//
// The result line: SCANBENCH key=value ... with connected=0/1, t= the seconds
// from the CONNECT to the caller's CONNECTED (or to giving up, or the limit),
// calls= the caller's keydowns before it connected and their lengths, and
// pend= the gateway's PENDINGs.
func TestScanBench(t *testing.T) {
	if os.Getenv("MERCURY_SCAN_BENCH") != "1" {
		t.Skip("a bench: set MERCURY_SCAN_BENCH=1 (utils/scan_bench.sh runs it)")
	}
	repoRoot := mustRepoRoot(t)
	bin := locateOrBuildMercury(t, repoRoot)

	envNum := func(name string, def float64) float64 {
		if v := os.Getenv(name); v != "" {
			f, err := strconv.ParseFloat(v, 64)
			if err != nil {
				t.Fatalf("bad %s %q", name, v)
			}
			return f
		}
		return def
	}
	dur := func(s float64) time.Duration { return time.Duration(s * float64(time.Second)) }
	seed := uint64(envNum("MERCURY_SCAN_SEED", 1))
	dwellS := envNum("MERCURY_SCAN_DWELL_S", 4)
	deafS := envNum("MERCURY_SCAN_DEAF_S", 0.5)
	otherS := envNum("MERCURY_SCAN_OTHER_S", dwellS)
	cycleS := dwellS + otherS
	rng := rand.New(rand.NewPCG(seed, 0x5ca9))
	phaseS := envNum("MERCURY_SCAN_PHASE_S", math.Floor(rng.Float64()*cycleS*10)/10)
	holdS := envNum("MERCURY_SCAN_HOLD_S", 60)
	hopCmds := os.Getenv("MERCURY_SCAN_HOP_CMDS") == "1"
	limitS := envNum("MERCURY_SCAN_LIMIT_S", 330)
	gain := envNum("MERCURY_SCAN_GAIN", 0.1)
	refRMS := envNum("MERCURY_SCAN_REF_RMS", scanRefRMS) * gain
	snrFwd, snrRev := math.NaN(), math.NaN()
	if v := os.Getenv("MERCURY_SCAN_SNR_DB"); v != "" {
		snrFwd = envNum("MERCURY_SCAN_SNR_DB", 0)
		snrRev = envNum("MERCURY_SCAN_SNR_REV_DB", snrFwd)
	}
	dwell, deaf, cycle, phase := dur(dwellS), dur(deafS), dur(cycleS), dur(phaseS)

	dir := t.TempDir()
	aRX := filepath.Join(dir, "a_rx.s32le.fifo")
	aTX := filepath.Join(dir, "a_tx.s32le.fifo")
	bRX := filepath.Join(dir, "b_rx.s32le.fifo")
	bTX := filepath.Join(dir, "b_tx.s32le.fifo")
	for _, p := range []string{aRX, aTX, bRX, bTX} {
		if err := syscall.Mkfifo(p, 0600); err != nil {
			t.Fatalf("mkfifo %s: %v", p, err)
		}
	}
	iniA := filepath.Join(dir, "caller.ini")
	if v := os.Getenv("MERCURY_SCAN_CALLER_INI"); v != "" {
		if err := os.WriteFile(iniA, []byte(strings.ReplaceAll(v, `\n`, "\n")+"\n"), 0600); err != nil {
			t.Fatal(err)
		}
	}

	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	start := func(name, rx, tx, ini string, port int, env ...string) (*exec.Cmd, *processWait, *os.File, *os.File) {
		stdout, stderr := tempLogFilesNamed(t, name)
		cmd := exec.CommandContext(ctx, bin, "-x", "fifo", "-i", rx, "-o", tx,
			"-p", fmt.Sprint(port), "-b", fmt.Sprint(port+100), "-m", "1", "-C", ini)
		cmd.Dir = repoRoot
		if len(env) > 0 {
			cmd.Env = append(os.Environ(), env...)
		}
		cmd.Stdout = stdout
		cmd.Stderr = stderr
		if err := startChild(cmd); err != nil {
			t.Fatalf("start mercury %s: %v", name, err)
		}
		return cmd, waitForProcess(cmd), stdout, stderr
	}
	aPort, bPort := freePortPair(t), freePortPair(t)
	cmdA, procA, outA, errA := start("A", aRX, aTX, iniA, aPort)
	defer func() { _ = stopProcess(t, cmdA, procA, outA.Name(), errA.Name()) }()
	cmdB, procB, outB, errB := start("B", bRX, bTX, filepath.Join(dir, "none.ini"), bPort,
		strings.Fields(os.Getenv("MERCURY_SCAN_GW_ENV"))...)
	defer func() { _ = stopProcess(t, cmdB, procB, outB.Name(), errB.Name()) }()

	// The host.  tuned: its radio is on the gateway's channel (it transmits
	// there); hears: tuned and past the deaf start.
	var (
		mu       sync.Mutex
		t0       time.Time
		holdTill time.Time
		stays    bool
	)
	state := func(now time.Time) (tuned, hears, held bool) {
		mu.Lock()
		defer mu.Unlock()
		if t0.IsZero() {
			return true, true, false // before the CONNECT: listening, idle
		}
		if stays || now.Before(holdTill) {
			return true, true, true
		}
		pos := (now.Sub(t0) + phase) % cycle
		return pos < dwell, pos >= deaf && pos < dwell, false
	}

	// A's keydowns, as the bridge sees them.
	var (
		km       sync.Mutex
		keyStart time.Time
		keys     []float64
		keyRMS   []float64
		keyPow   float64
		keyN     int
	)
	onA := func(now time.Time, chunk []byte) {
		var p float64
		nz := false
		for i := 0; i+4 <= len(chunk); i += 4 {
			v := float64(int32(binary.LittleEndian.Uint32(chunk[i:])))
			if v != 0 {
				nz = true
			}
			p += v * v
		}
		km.Lock()
		defer km.Unlock()
		switch {
		case nz && keyStart.IsZero():
			keyStart, keyPow, keyN = now, 0, 0
			fallthrough
		case nz:
			keyPow += p
			keyN += len(chunk) / 4
		case !nz && !keyStart.IsZero():
			keys = append(keys, now.Sub(keyStart).Seconds())
			keyRMS = append(keyRMS, math.Sqrt(keyPow/float64(keyN)))
			keyStart = time.Time{}
		}
	}

	// noise sigma for an SNR in 3 kHz, 8 kHz sampling
	sigma := func(snr float64) float64 {
		if math.IsNaN(snr) {
			return 0
		}
		return refRMS / math.Sqrt(math.Pow(10, snr/10)*3000.0/4000.0)
	}
	nA := rand.New(rand.NewPCG(seed, 1))
	nB := rand.New(rand.NewPCG(seed, 2))
	go scanBridge(ctx, aTX, bRX, gain, sigma(snrFwd), nA, onA, func(now time.Time) bool { _, h, _ := state(now); return h })
	go scanBridge(ctx, bTX, aRX, gain, sigma(snrRev), nB, nil, func(now time.Time) bool { tu, _, _ := state(now); return tu })

	connA, err := waitForTCP(ctx, "127.0.0.1", aPort, controlPortTimeout, procA)
	if err != nil {
		t.Fatalf("mercury A control port: %v", err)
	}
	defer connA.Close()
	connB, err := waitForTCP(ctx, "127.0.0.1", bPort, controlPortTimeout, procB)
	if err != nil {
		t.Fatalf("mercury B control port: %v", err)
	}
	defer connB.Close()
	rwA := bufio.NewReadWriter(bufio.NewReader(connA), bufio.NewWriter(connA))
	rwB := bufio.NewReadWriter(bufio.NewReader(connB), bufio.NewWriter(connB))
	setup := func(conn net.Conn, rw *bufio.ReadWriter, call string, cmds ...string) {
		for _, c := range append([]string{"MYCALL " + call}, cmds...) {
			if got := sendControlCommand(t, conn, rw, c); !strings.HasPrefix(got, "OK") {
				t.Fatalf("%s %q: got %q", call, c, got)
			}
			if strings.HasPrefix(c, "MYCALL") {
				if line, err := rw.ReadString('\r'); err != nil || !strings.HasPrefix(line, "REGISTERED") {
					t.Fatalf("%s after MYCALL: %q, %v", call, line, err)
				}
			}
		}
	}
	var aCmds []string
	if v := os.Getenv("MERCURY_SCAN_RETRIES"); v != "" {
		aCmds = append(aCmds, "RETRIES "+v)
	}
	setup(connA, rwA, "TESTA", aCmds...)
	setup(connB, rwB, "TESTB", "LISTEN ON")
	_ = connA.SetDeadline(time.Time{})
	_ = connB.SetDeadline(time.Time{})

	var wB sync.Mutex
	sendB := func(cmd string) {
		wB.Lock()
		defer wB.Unlock()
		_, _ = rwB.WriteString(cmd + "\r")
		_ = rwB.Flush()
	}

	var (
		tl    sync.Mutex
		lines []string
		pend  int
	)
	note := func(who, line string) {
		tl.Lock()
		defer tl.Unlock()
		mu.Lock()
		at := time.Since(t0).Seconds()
		mu.Unlock()
		lines = append(lines, fmt.Sprintf("%6.1f %s %s", at, who, line))
	}

	go func() { // the host reads its TNC
		for {
			line, err := rwB.ReadString('\r')
			if err != nil {
				return
			}
			line = strings.TrimSuffix(line, "\r")
			switch {
			case line == "PENDING":
				mu.Lock()
				holdTill = time.Now().Add(dur(holdS))
				mu.Unlock()
				tl.Lock()
				pend++
				tl.Unlock()
			case line == "CANCELPENDING" || line == "DISCONNECTED":
				mu.Lock()
				holdTill = time.Time{}
				stays = false
				mu.Unlock()
			case strings.HasPrefix(line, "CONNECTED"):
				mu.Lock()
				stays = true
				mu.Unlock()
			}
			if strings.HasPrefix(line, "PENDING") || strings.HasPrefix(line, "CANCEL") ||
				strings.HasPrefix(line, "CONNECTED") || strings.HasPrefix(line, "DISCONNECTED") {
				note("B", line)
			}
		}
	}()

	if hopCmds { // the host tells the TNC as it leaves and comes back
		go func() {
			tick := time.NewTicker(50 * time.Millisecond)
			defer tick.Stop()
			was := true
			for {
				select {
				case <-ctx.Done():
					return
				case now := <-tick.C:
					tu, _, _ := state(now)
					if tu != was {
						if tu {
							sendB("LISTEN ON")
						} else {
							sendB("LISTEN OFF")
						}
						note("H", map[bool]string{true: "LISTEN ON", false: "LISTEN OFF"}[tu])
						was = tu
					}
				}
			}
		}()
	}

	done := make(chan string, 1)
	go func() {
		for {
			line, err := rwA.ReadString('\r')
			if err != nil {
				return
			}
			line = strings.TrimSuffix(line, "\r")
			if strings.HasPrefix(line, "CONNECTED") {
				note("A", line)
				done <- "connected"
				return
			}
			if strings.HasPrefix(line, "DISCONNECTED") {
				note("A", line)
				done <- "gave_up"
				return
			}
		}
	}()

	mu.Lock()
	t0 = time.Now()
	mu.Unlock()
	if _, err := rwA.WriteString("CONNECT TESTA TESTB\r"); err != nil {
		t.Fatal(err)
	}
	if err := rwA.Flush(); err != nil {
		t.Fatal(err)
	}
	result := "limit"
	select {
	case result = <-done:
	case <-time.After(dur(limitS)):
	}
	el := time.Since(t0).Seconds()

	km.Lock()
	ks := make([]string, len(keys))
	for i, k := range keys {
		ks[i] = fmt.Sprintf("%.1f@%.0f", k, keyRMS[i])
	}
	km.Unlock()
	tl.Lock()
	np := pend
	tl.Unlock()
	snrS := func(v float64) string {
		if math.IsNaN(v) {
			return "clean"
		}
		return fmt.Sprintf("%g", v)
	}
	res := fmt.Sprintf("SCANBENCH dwell=%g deaf=%g other=%g phase=%g hold=%g hop=%d snr=%s snr_rev=%s "+
		"retries=%s ini=%q gw_env=%q seed=%d connected=%d result=%s t=%.1f calls=%d pend=%d keys=%s",
		dwellS, deafS, otherS, phaseS, holdS, map[bool]int{false: 0, true: 1}[hopCmds], snrS(snrFwd), snrS(snrRev),
		os.Getenv("MERCURY_SCAN_RETRIES"), os.Getenv("MERCURY_SCAN_CALLER_INI"), os.Getenv("MERCURY_SCAN_GW_ENV"), seed,
		map[bool]int{false: 0, true: 1}[result == "connected"], result, el, len(ks), np, strings.Join(ks, ","))
	tl.Lock()
	t.Logf("%s\n%s", res, strings.Join(lines, "\n"))
	tl.Unlock()
	if out := os.Getenv("MERCURY_SCAN_OUT"); out != "" {
		f, err := os.OpenFile(out, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0644)
		if err == nil {
			_, _ = fmt.Fprintln(f, res)
			_ = f.Close()
		}
	}
}

// scanRefRMS is the RMS, in s32 units, of the caller's first CALL as this
// bridge sees it (the DATAC16 control frame at Mercury's default drive):
// 8.35e8 and 8.36e8 for the two fast CALLs of a clean run of this bench
// (the keys= field of the result line gives each keydown's length and RMS).
// The SNR the bench reports is that frame's, in 3 kHz.  The MFSK CALLs that
// follow are constant envelope and come out 2.6 dB stronger at the same
// drive (1.12e9), as on a radio driven to the same peak.
const scanRefRMS = 8.35e8

// scanBridge carries one direction in real time, 100 ms at a time, as
// pacedBridge does, scaling the sender's audio by gain, adding white noise of
// deviation sigma (s32 units) to everything, and passing the sender's audio
// only while hears() says so (the
// rest of the time the receiver hears noise alone: its radio is on another
// frequency).  tap, if not nil, sees the sender's audio as sent.
func scanBridge(ctx context.Context, txPath, rxPath string, gain, sigma float64, rng *rand.Rand,
	tap func(time.Time, []byte), hears func(time.Time) bool) {
	rxFD, err := waitForFIFOOpen(ctx, rxPath, syscall.O_WRONLY|syscall.O_NONBLOCK)
	if err != nil {
		return
	}
	_ = syscall.SetNonblock(rxFD, false)
	rxF := os.NewFile(uintptr(rxFD), rxPath)
	txFD, err := waitForFIFOOpen(ctx, txPath, syscall.O_RDONLY|syscall.O_NONBLOCK)
	if err != nil {
		rxF.Close()
		return
	}
	txF := os.NewFile(uintptr(txFD), txPath)
	go func() { <-ctx.Done(); txF.Close(); rxF.Close() }()

	const chunk = 3200 // 100 ms of s32le at 8 kHz
	var acc []byte
	buf := make([]byte, 8192)
	tick := time.NewTicker(100 * time.Millisecond)
	defer tick.Stop()
	for {
		var now time.Time
		select {
		case <-ctx.Done():
			return
		case now = <-tick.C:
		}
		for len(acc) < chunk*4 {
			n, err := syscall.Read(txFD, buf)
			if n <= 0 || err != nil {
				break
			}
			acc = append(acc, buf[:n]...)
		}
		in := make([]byte, chunk)
		n := len(acc) / 4 * 4
		if n > chunk {
			n = chunk
		}
		if n > 0 {
			copy(in, acc[:n])
			acc = acc[n:]
		}
		if tap != nil {
			tap(now, in)
		}
		pass := hears(now)
		out := make([]byte, chunk)
		for i := 0; i < chunk; i += 4 {
			v := 0.0
			if pass {
				v = gain * float64(int32(binary.LittleEndian.Uint32(in[i:])))
			}
			if sigma > 0 {
				v += sigma * rng.NormFloat64()
			}
			if v > math.MaxInt32 {
				v = math.MaxInt32
			} else if v < math.MinInt32 {
				v = math.MinInt32
			}
			binary.LittleEndian.PutUint32(out[i:], uint32(int32(v)))
		}
		if _, err := rxF.Write(out); err != nil {
			return
		}
	}
}
