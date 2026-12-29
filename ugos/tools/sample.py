"""Make a short, self-contained test clip for the NAS. Requires FFmpeg."""
# SPDX-License-Identifier: GPL-3.0-only
from pathlib import Path
import argparse
import subprocess
import tempfile


def sample(output):
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temp:
        captions = Path(temp) / 'test.srt'
        captions.write_text('1\n00:00:00,200 --> 00:00:03,900\nOrange Encoder  |  1080p  30 fps\n\n'
                            '2\n00:00:04,000 --> 00:00:07,900\n字幕测试  ·  片长 8 秒\n',
                            encoding='utf-8')
        subprocess.run([
            'ffmpeg', '-hide_banner', '-loglevel', 'error', '-n',
            '-f', 'lavfi', '-i', 'testsrc2=size=1920x1080:rate=30:duration=8',
            '-f', 'lavfi', '-i', 'sine=frequency=600:sample_rate=48000:duration=8',
            '-f', 'lavfi', '-i', 'anullsrc=sample_rate=48000:channel_layout=stereo:duration=8',
            '-i', captions, '-map', '0:v', '-map', '1:a', '-map', '2:a', '-map', '3:s',
            '-c:v', 'libx264', '-threads:v', '4', '-preset', 'fast', '-crf', '24',
            '-c:a', 'aac', '-b:a', '128k', '-ac:a:0', '2', '-filter:a:0',
            'atrim=end=0.075,afade=t=out:st=0.04:d=0.035,volume=0.25,apad=whole_dur=1,aloop=loop=7:size=48000',
            '-metadata:s:a:0', 'title=每秒短音', '-disposition:a:0', 'default',
            '-metadata:s:a:1', 'title=静音对照', '-c:s', 'srt', '-metadata:s:s:0', 'language=chi',
            '-metadata:s:s:0', 'title=内封字幕', '-t', '8', output
        ], check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    sample(parser.parse_args().output)
