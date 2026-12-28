#!/usr/bin/env python3
"""Replay a recorded input file on a Windows PC over SSH and report frame statistics.

The game runs in the logged-in desktop session through a temporary scheduled task.
Everything lives in %LOCALAPPDATA%\\Sonic4Recomp\\perflab: saves and trophies go to
a folder emptied for each run, so the player's own save is never used.

  windows_bench.py --host user@pc --key KEY --rec splash.rec --exe base=out/a.exe \
      --exe new=out/b.exe --rounds 3 --out DIR --env PS3RECOMP_GL_FPS=1

Versions alternate inside each round. Presents are counted from PS3_FRAMELOG.
"""
import argparse, base64, re, subprocess, sys, time
from pathlib import Path

BASE = r"C:\Users\Administrator\AppData\Local\Sonic4Recomp"
LAB = BASE + r"\perflab"
PREP = BASE + r"\Games\NPEB00153\Prepared"
TASK = "Sonic4PerfLab"
SHOT = r"""param($dir, $at)
Add-Type -AssemblyName System.Drawing
$t0 = Get-Date
foreach ($s in $at.Split(',')) {
  $w = [double]$s - ((Get-Date) - $t0).TotalSeconds; if ($w -gt 0) { Start-Sleep -Milliseconds ($w * 1000) }
  $b = New-Object Drawing.Bitmap 1920, 1080
  [Drawing.Graphics]::FromImage($b).CopyFromScreen(0, 0, 0, 0, $b.Size)
  $b.Save("$dir\shot_$s.png"); $b.Dispose()
}
"""


def ssh(a, script, timeout=60):
    enc = base64.b64encode(("$ProgressPreference='SilentlyContinue'\n" + script).encode("utf-16le")).decode()
    r = subprocess.run(["ssh", "-i", a.key, "-o", "BatchMode=yes", a.host, f"powershell -NoProfile -EncodedCommand {enc}"],
                       stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
    return "\n".join(l for l in r.stdout.decode("cp1252", "replace").splitlines() if "CLIXML" not in l and not l.startswith("<Objs"))


def scp(a, src, dst):
    subprocess.run(["scp", "-q", "-C", "-i", a.key, "-o", "BatchMode=yes", *src, dst], check=True, timeout=120)


def remote(a, path):
    return f"{a.host}:{path[len('C:/Users/Administrator/'):]}" if path.startswith("C:/Users/Administrator/") else f"{a.host}:{path}"


def env_for(a, label):
    e = {"PS3_VERBOSE": "0", "PS3_VFS_ROOT": PREP + r"\runtime_disc_root",
         "PS3_HDD0_ROOT": LAB + r"\state\dev_hdd0", "PS3_HDD1_ROOT": LAB + r"\state\dev_hdd1",
         "PS3_FLASH2_ROOT": LAB + r"\state\dev_flash2", "PS3_FLASH3_ROOT": LAB + r"\state\dev_flash3",
         "PS3_GAMEDATA_ROOT": LAB + r"\gamedata", "PS3_NATIVE_CONTENT_ID": "NPEB00153", "PS3_PRIO_START": "1",
         "PS3RECOMP_KEYS_FILE": r"C:\Users\Administrator\Downloads\sonic4recomp.keys",
         "PS3RECOMP_AUDIO_EXPERIMENTAL_SUPPRESS_NOTIFY": "0", "PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1": "1",
         "PS3RECOMP_NATIVE_STOP_HOLD_MS": "600000", "PS3RECOMP_ENG_VCACHE": "0", "PS3RECOMP_ENG_VCACHE_STATS": "0",
         "PS3RECOMP_ENG_FEEDBACK_PER_PASS": "1", "PS3RECOMP_GCM_PPU_PUT_KICK": "1", "PS3RECOMP_GRAPHICS_BACKEND": "opengl",
         "PS3RECOMP_GL_WINDOW": "1", "PS3RECOMP_GL_WIDTH": "1280", "PS3RECOMP_GL_HEIGHT": "720",
         "PS3RECOMP_GL_GUEST_PROGRAMS": "1", "PS3RECOMP_FULLSCREEN": "1", "PS3RECOMP_GL_SHADER_QUALITY": "low",
         "PS3RECOMP_GL_MSAA": "0", "RSX_VK_PRESENT_MODE": "immediate", "PS3RECOMP_FPS_LIMIT": "60",
         "PS3RECOMP_PREP": "1", "PS3RECOMP_PREP_DIR": LAB + r"\prep", "PAD_REPLAY_STAGE": "1",
         "PS3_ENTER_BUTTON": "cross", "SONIC4_TROPHY_NOTIFY": "0", "PS3RECOMP_VK_FPS": "1", "PS3RECOMP_FRAME_TIMING": "1",
         "PS3_FRAMELOG": LAB + r"\out\framelog.txt", "PAD_REPLAY": LAB + r"\bench.rec"}
    for t in ("S", "10", "9", "5", "7"):
        e["PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE" + t] = "1"
    for item in a.env:
        who, _, kv = item.partition(":") if re.match(r"^[\w-]+:[A-Z]", item) else ("", "", item)
        if who in ("", label):
            k, v = kv.split("=", 1)
            e[k] = v
    return e


def pct(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * p))] if v else 0.0


def parse(folder, lo, hi):
    rows = [l.split() for l in (folder / "framelog.txt").read_text().splitlines()[1:]]
    flips = [(int(r[0]), int(r[2]), int(r[3])) for r in rows if len(r) == 4 and r[1] == "1"]
    win = flips[lo:hi]
    speed = ""
    marks = [tuple(map(int, m)) for m in re.findall(r"\[replay\] step=(\d+) t_us=(\d+) skipped=(\d+)", (folder / "stderr.log").read_text(errors="replace"))]
    if marks:  # stage replay: the same 1500 game steps in every version
        m0, m1 = next(m for m in marks if m[0] >= 150), max((m for m in marks if m[0] <= 1650), key=lambda m: m[0])
        win = [f for f in flips if m0[1] <= f[0] <= m1[1]]
        speed = f"game speed={(m1[0] - m0[0]) / 59.94 / ((m1[1] - m0[1]) / 1e6) * 100:.0f}% (steps {m0[0]}-{m1[0]}) "
    if len(win) < 50:
        return f"only {len(flips)} presents"
    dt = [(b[0] - a[0]) / 1000 for a, b in zip(win, win[1:])]
    span = (win[-1][0] - win[0][0]) / 1e6
    worst = sorted(dt)[-max(1, len(dt) // 100):]
    fps = lambda a, b: (b - a - 1) / ((flips[b - 1][0] - flips[a][0]) / 1e6) if b <= len(flips) else 0
    err = (folder / "stderr.log").read_text(errors="replace")
    t0 = win[0][0] / 1e6; t1 = win[-1][0] / 1e6
    steps = [float(m) for m in re.findall(r"\[frame-timing\][^\n]*?steps/s[= ]+([\d.]+)", err)]
    cpu = []
    cf = folder / "counters.csv"
    head = ""
    if cf.exists():
        lines = [l.replace('"', "").split(",") for l in cf.read_text("cp1252").splitlines() if l.startswith('"')]
        n = max(1, int(span)); body = lines[1:][-n - 4:-4] or lines[1:]
        def col(i):
            v = []
            for r in body:
                try: v.append(float(r[i]))
                except (ValueError, IndexError): pass
            return sum(v) / len(v) if v else 0
        cols = lines[0]
        head = (f" | cpu={col(1):.0f}% clock={col(2) * 23.94 / 1000:.2f}GHz game={col(3):.0f}% ws={col(4) / 1e6:.0f}MB"
                f" zone={max([float(r[5]) for r in body if len(r) > 5 and r[5].strip()] or [0]) - 273.15:.0f}C")
        for i in range(6, len(cols)):
            if col(i) >= 1: head += f" gpu={col(i):.0f}%"
    third = lambda k: (lambda w: (len(w) - 1) / ((w[-1][0] - w[0][0]) / 1e6))(win[len(win) * k // 3:len(win) * (k + 1) // 3])
    parts = f"thirds={third(0):.0f}/{third(1):.0f}/{third(2):.0f}" if speed else f"light={fps(1300, 1590):.1f} heavy={fps(1840, 2290):.1f}"
    st = re.search(r"\[replay\] step=150 t_us=(\d+)", err)
    if st:  # the first steps of the stage, where new effects appear
        t = int(st[1]) - 2502500
        first = [(b[0] - a[0]) / 1000 for a, b in zip(flips, flips[1:]) if t <= a[0] <= t + 10_000_000]
        play = err[err.find("[replay] stage on screen"):]
        speed += f"first10s worst={max(first or [0]):.0f}ms >50ms:{sum(x > 50 for x in first)} new-shaders={len(re.findall(r'rsx engine. pipeline', play))} "
    sil = [tuple(float(v or 0) for v in m) for m in re.findall(r"silent ([\d.]+)%.*?underruns (\d+).*?holes (\d+)\+\d+(?:, jumps (\d+))?", err)][3:]
    audio = f" | audio silent={sum(x[0] for x in sil) / len(sil):.1f}% late/s={sum(x[2] for x in sil) / len(sil) / 5:.1f} underruns={sum(x[1] for x in sil):.0f}" if sil else ""
    if sil and ", jumps " in err:                    # older builds do not count them
        audio += f" jumps/s={sum(x[3] for x in sil) / len(sil) / 5:.1f}"
    return (f"{speed}fps={len(dt) / span:.1f} min1s={min_second(win):.0f} 1%low={1000 / (sum(worst) / len(worst)):.1f} "
            f"p50={pct(dt, .5):.1f} p95={pct(dt, .95):.1f} p99={pct(dt, .99):.1f} max={max(dt):.0f}ms "
            f"present={sum(w[1] for w in win) / len(win) / 1000:.2f} drain={sum(w[2] for w in win) / len(win) / 1000:.2f}ms "
            f"{parts}{head}{audio}"
            f"{'' if 'PAD_REPLAY complete' in err else ' REPLAY-INCOMPLETE'}")


def min_second(win):
    b = {}
    for t, _, _ in win:
        b[(t - win[0][0]) // 1000000] = b.get((t - win[0][0]) // 1000000, 0) + 1
    full = [b.get(i, 0) for i in range(max(b))]
    return min(full) if full else 0


def setup(a):
    print(ssh(a, rf"""
New-Item -ItemType Directory -Force '{LAB}\out','{LAB}\gamedata','{LAB}\state' | Out-Null
if (!(Test-Path '{LAB}\state\dev_hdd0')) {{ foreach ($d in 'dev_hdd0','dev_hdd1','dev_flash2','dev_flash3') {{ Copy-Item '{PREP}\state\'$d '{LAB}\state' -Recurse -EA SilentlyContinue; if (!(Test-Path "{LAB}\state\$d")) {{ Copy-Item "{PREP}\state\$d" '{LAB}\state' -Recurse }} }} }}
"ready"
""", 120))


def run(a, label, name):
    out = Path(a.out) / name
    out.mkdir(parents=True, exist_ok=True)
    env = env_for(a, label)
    bat = "@echo off\r\n" + "".join(f"set {k}={v}\r\n" for k, v in env.items())
    if a.shot:  # pictures of the desktop, N seconds after the start (not for timing runs)
        ps = out / "shot.ps1"
        ps.write_text(SHOT, newline="")
        scp(a, [str(ps)], remote(a, LAB.replace("\\", "/")))
        bat += f'start "" /b powershell -NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File "{LAB}\\shot.ps1" "{LAB}\\out" {a.shot}\r\n'
    if a.front:  # a scheduled task's window stays behind the taskbar, a player's does not
        scp(a, [a.front], remote(a, LAB.replace("\\", "/")) + "/front.exe")
        bat += f'start "" /b "{LAB}\\front.exe" "{LAB}\\out\\front.txt"\r\n'
    bat += f'cd /d "{LAB}\\state"\r\n"{LAB}\\{label}\\ps3-native-module.exe" "{PREP}\\self\\EU_Retail.ELF" > "{LAB}\\out\\stdout.log" 2> "{LAB}\\out\\stderr.log"\r\n'
    (out / "run.bat").write_text(bat, newline="")
    vbs = out / "hidden.vbs"  # starts the .bat without a console window
    vbs.write_text(f'CreateObject("WScript.Shell").Run Chr(34) & "{LAB}\\run.bat" & Chr(34), 0, True\r\n', newline="")
    scp(a, [str(out / "run.bat"), str(vbs)], remote(a, LAB.replace("\\", "/")))
    ctr = ("'\\Processor(_Total)\\% Processor Time','\\Processor Information(_Total)\\% Processor Performance',"
           "'\\Process(ps3-native-module)\\% Processor Time','\\Process(ps3-native-module)\\Working Set',"
           "'\\Thermal Zone Information(\\_TZ.THM)\\Temperature'")
    # --sample AT: SECONDS of instruction pointer samples, AT seconds after the start
    sample = (f"Start-Sleep {a.sample - 6}; & '{LAB}\\sampler.exe' $p.Id {a.sample_len} '{LAB}\\out\\samples.txt'\n" if a.sample else "")
    msg = ssh(a, rf"""
if (Get-Process ps3-native-module -EA SilentlyContinue) {{ 'BUSY: a game is already running'; exit }}
Remove-Item '{LAB}\out\*' -Force -Recurse -EA SilentlyContinue
Remove-Item '{LAB}\gamedata\*' -Force -Recurse -EA SilentlyContinue
New-Item -ItemType Directory -Force '{LAB}\prep' | Out-Null
{"" if a.keep_prep else f"Remove-Item '{LAB}\\prep\\*' -Force -Recurse -EA SilentlyContinue"}
Copy-Item '{LAB}\seed.bin' '{LAB}\prep\seed.bin' -Force
$act = New-ScheduledTaskAction -Execute 'wscript.exe' -Argument '"{LAB}\hidden.vbs"'
$pr = New-ScheduledTaskPrincipal -UserId 'Administrator' -LogonType Interactive -RunLevel Limited
$st = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -Priority 5
Register-ScheduledTask -TaskName '{TASK}' -Action $act -Principal $pr -Settings $st -Force | Out-Null
Start-ScheduledTask -TaskName '{TASK}'
$p = $null; for ($i = 0; $i -lt 40 -and !$p; $i++) {{ Start-Sleep -Milliseconds 250; $p = Get-Process ps3-native-module -EA SilentlyContinue }}
if (!$p) {{ 'NO PROCESS'; exit }}
Start-Sleep 6
$g = (Get-Counter -ListSet 'GPU Engine').PathsWithInstances | ? {{ $_ -like "*pid_$($p.Id)_*engtype_3D*Utilization*" }}
$c = @({ctr}) + @($g | ? {{ $_ }})
$tp = Start-Process typeperf -ArgumentList (($c | % {{ '"' + $_ + '"' }}) -join ' '), '-si 1 -f CSV -y -o "{LAB}\out\counters.csv"' -PassThru -WindowStyle Hidden
{sample}if (!$p.WaitForExit({a.limit * 1000})) {{ 'TIMEOUT'; Stop-Process -Id $p.Id -Force }}
Stop-Process -Id $tp.Id -Force -EA SilentlyContinue
Unregister-ScheduledTask -TaskName '{TASK}' -Confirm:$false
'done'
""", a.limit + 60).strip()
    if "BUSY" in msg or "NO PROCESS" in msg:
        return msg
    scp(a, [remote(a, (LAB + r"\out\*").replace("\\", "/"))], str(out))
    return ("" if msg.endswith("done") and "TIMEOUT" not in msg else msg + " ") + parse(out, a.lo, a.stop - 5)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--host", required=True); p.add_argument("--key", required=True)
    p.add_argument("--rec", required=True); p.add_argument("--out", required=True)
    p.add_argument("--exe", action="append", required=True, help="LABEL=FILE, or LABEL when already uploaded")
    p.add_argument("--env", action="append", default=[], help="K=V, or LABEL:K=V for one version")
    p.add_argument("--rounds", type=int, default=1)
    p.add_argument("--lo", type=int, default=1300); p.add_argument("--stop", type=int, default=2300)
    p.add_argument("--sample", type=int, default=0, help="profile this many seconds after the start (needs perflab\\sampler.exe)")
    p.add_argument("--sample-len", type=int, default=8)
    p.add_argument("--keep-prep", action="store_true", help="keep prepared shaders between runs (default: every run is a first run)")
    p.add_argument("--front", default="", help="front.exe built from windows_front.c: give the game the foreground")
    p.add_argument("--shot", default="", help="seconds after the start to photograph the screen, e.g. 20,30,40")
    p.add_argument("--limit", type=int, default=150)
    a = p.parse_args()
    a.host = a.host if "@" in a.host else "administrator@" + a.host
    Path(a.out).mkdir(parents=True, exist_ok=True)
    setup(a)
    rec = Path(a.rec).read_text().splitlines()
    cut = [l for l in rec if l.startswith("#") or int(l.split()[0]) < 5000 and any(int(x.split()[0]) >= 100000 for x in rec if x[:1].isdigit()) or int(l.split()[0]) < a.stop or int(l.split()[0]) >= 100000]
    if not any(l.startswith("1000") or l.startswith("101") for l in cut):
        cut.append(f"{a.stop} 0x0000 128 128 128 128")
    tmp = Path(a.out) / "bench.rec"; tmp.write_text("\n".join(cut) + "\n")
    scp(a, [str(tmp)], remote(a, (LAB + r"\bench.rec").replace("\\", "/")))
    scp(a, [str(Path(__file__).resolve().parents[2] / "launcher/assets/shader-seed.bin")], remote(a, (LAB + r"\seed.bin").replace("\\", "/")))
    labels = []
    for e in a.exe:
        label, _, f = e.partition("=")
        labels.append(label)
        if f:
            ssh(a, rf"New-Item -ItemType Directory -Force '{LAB}\{label}' | Out-Null; if (!(Test-Path '{LAB}\{label}\spirv-cross-c-shared.dll')) {{ Copy-Item '{LAB}\base\spirv-cross-c-shared.dll' '{LAB}\{label}' }}")
            scp(a, [f], remote(a, rf"{LAB}\{label}\ps3-native-module.exe".replace("\\", "/")))
    for r in range(1, a.rounds + 1):
        for l in labels if r % 2 else labels[::-1]:
            print(f"{l:10} r{r}: {run(a, l, f'{l}_r{r}')}", flush=True)
