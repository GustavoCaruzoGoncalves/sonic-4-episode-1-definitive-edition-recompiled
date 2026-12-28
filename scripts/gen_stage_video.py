#!/usr/bin/env python3
"""Make launcher/assets/splash_hill.m1v, the video behind the launcher's first page.

The recording comes from the Linux runtime itself, without a window: write its frames to a
pipe and play Splash Hill Zone Act 1 from a script, on an empty save:

    mkfifo frames
    PS3RECOMP_VK_WIDTH=2150 PS3RECOMP_VK_HEIGHT=900 PS3RECOMP_VK_DUMP=frames PS3RECOMP_VK_DUMP_EVERY=2 \\
    SDL_VIDEODRIVER=dummy PS3_MUTE=1 PAD_CLOCK=flips PAD_STICK=250,128,128,128,1850,99999 \\
    PAD_SCRIPT=365:0x4000,1282:0x0008,1473:0x4000,1966:0x4000,2060:0x4000,2150:0x4000,2240:0x4000,2330:0x4000 \\
    ps3-native EU_Retail.ELF

(the other variables are the ones the launcher sets). Each frame is a PPM file in the pipe.
Keep frames 925 to 1199 in memory and encode them (run.mkv, 30 fps, nearly lossless) when the
game has ended: a reader or a machine that is too slow changes the run. Then:

    scripts/gen_stage_video.py run.mkv
    scripts/gen_stage_video.py run.mkv --width 800 --rate 4000 --out launcher/assets/splash_hill_mobile.m1v
"""
import argparse
import subprocess
import tempfile
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "launcher/assets/splash_hill.m1v"

p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("recording")
p.add_argument("--out", default=str(OUT))
p.add_argument("--first", type=int, default=12, help="first frame of the run used")
p.add_argument("--last", type=int, default=247, help="frame after the last one used")
p.add_argument("--cut", type=int, nargs=2, default=(79, 103), help="frames left out: Sonic stands still there")
p.add_argument("--blend", type=int, default=15, help="frames in which the end fades into the start")
p.add_argument("--width", type=int, default=1280)
p.add_argument("--rate", type=int, default=12000, help="kbit/s")
a = p.parse_args()

# The part of the picture without the score (top) and the lives (bottom left), of a 21:9 recording.
crop = f"crop=iw*0.8:ih*0.77:iw*0.2:ih*0.23,scale={a.width}:-16:flags=lanczos,setsar=1,format=yuv420p"
kept = f"select='between(n,{a.first},{a.cut[0] - 1})+between(n,{a.cut[1]},{a.last - 1})',setpts=N/30/TB"
count = a.last - a.first - (a.cut[1] - a.cut[0])
graph = (
    f"[0:v]{kept},{crop},split[x][y];"
    f"[x]trim=start_frame={a.blend},setpts=PTS-STARTPTS[run];"
    f"[y]trim=end_frame={a.blend},setpts=PTS-STARTPTS[head];"
    f"[run][head]xfade=transition=fade:duration={a.blend / 30}:offset={(count - 2 * a.blend) / 30}[v]"
)
with tempfile.TemporaryDirectory() as tmp:
    for n in (1, 2):
        subprocess.run(
            ["ffmpeg", "-y", "-v", "error", "-i", a.recording, "-filter_complex", graph, "-map", "[v]", "-r", "30",
             "-c:v", "mpeg1video", "-b:v", f"{a.rate}k", "-g", "60", "-bf", "2", "-trellis", "2", "-mbd", "rd",
             "-cmp", "2", "-subcmp", "2", "-pass", str(n), "-passlogfile", f"{tmp}/pass", "-f", "mpeg1video",
             a.out if n == 2 else "/dev/null"],
            check=True,
        )
print(a.out, Path(a.out).stat().st_size)
