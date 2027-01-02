"""TEST BENCH ONLY. python guard.py exe... : runs the stress test and says where it hangs."""
import mmap, struct, subprocess, sys, time
from concurrent.futures import ThreadPoolExecutor

def one(job):
    exe, mode, n = job
    tag = f"guard{abs(hash(job))}"
    with mmap.mmap(-1, 8, tagname=tag) as m:
        t = time.time()
        p = subprocess.Popen([exe, mode, tag])
        try:
            p.wait(25)
            return exe, mode, f"finished in {time.time() - t:.0f} s"
        except subprocess.TimeoutExpired:
            a = struct.unpack("ii", m[:8]); time.sleep(3); b = struct.unpack("ii", m[:8])
            p.kill()
            return exe, mode, f"{'HUNG' if a == b else 'slow'} at round {b[0]} step {b[1]}"

if __name__ == "__main__":
    jobs = [(e, mode, n) for e in sys.argv[1:] for mode in ("plain", "alloc") for n in range(5)]
    with ThreadPoolExecutor(1) as pool:
        for r in pool.map(one, jobs):
            print("GUARD", *r, flush=True)
