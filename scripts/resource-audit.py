#!/usr/bin/env python3
"""Sample Linux background-app resources without collecting window or input data."""
import argparse
import collections
import json
import os
from pathlib import Path
import time


def snapshot():
    rows={}
    for p in Path('/proc').iterdir():
        if not p.name.isdigit():continue
        try:
            name=(p/'comm').read_text().strip()
            args=(p/'cmdline').read_bytes()
            stat=(p/'stat').read_text().rsplit(')',1)[1].split()
            if name not in ('gikey','givoice','xdg-desktop-por') and not (b'/desk/' in args and b'python' in args):continue
            fds=list((p/'fd').iterdir());types=collections.Counter()
            dead=0
            for fd in fds:
                link=os.readlink(fd)
                kind='pidfd' if link=='anon_inode:[pidfd]' else 'socket' if link.startswith('socket:') else 'other'
                types[kind]+=1
                if kind=='pidfd' and '\nPid:\t-1\n' in ('\n'+(p/'fdinfo'/fd.name).read_text()):dead+=1
            rows[p.name]={'name':name,'parent':int(stat[1]),'state':stat[0],'start':int(stat[19]),
                'cpu_ticks':int(stat[11])+int(stat[12]),'rss_bytes':int(stat[21])*os.sysconf('SC_PAGE_SIZE'),
                'threads':int(stat[17]),'fds':len(fds),'fd_types':dict(types),'dead_pidfds':dead}
        except (OSError,ValueError,IndexError):continue
    return rows


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--duration',type=float,default=120)
    ap.add_argument('--interval',type=float,default=2)
    ap.add_argument('--output',type=Path,required=True)
    args=ap.parse_args()
    if args.duration<0 or args.interval<=0:ap.error('duration must be nonnegative; interval must be positive')
    args.output.parent.mkdir(parents=True,exist_ok=True)
    previous={};started=time.monotonic();last=started
    with args.output.open('w') as f:
        args.output.chmod(0o600)
        while True:
            now=time.monotonic();rows=snapshot()
            for pid,r in rows.items():
                old=previous.get(pid)
                if old and old['start']==r['start']:
                    r['cpu_percent']=round((r['cpu_ticks']-old['cpu_ticks'])/os.sysconf('SC_CLK_TCK')/max(now-last,.001)*100,3)
            f.write(json.dumps({'elapsed':round(now-started,3),'processes':rows})+'\n');f.flush()
            previous=rows;last=now
            if now-started>=args.duration:break
            time.sleep(min(args.interval,args.duration-(now-started)))
    print(args.output)


if __name__=='__main__':main()
