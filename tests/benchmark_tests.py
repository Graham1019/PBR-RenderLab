"""CPU parser tests with synthetic records only. No GL device is used or measured."""
from copy import deepcopy

from run_benchmark_checks import verify_frames


def fixture():
    gpu=[("valid",2.),("ring_full",None),("pending",None),("invalid_counter",None),("valid",3.)]
    frames=[{"frame":i,"cpu_submit_ms":2.,"wall_interval_ms":3.,"gpu_status":status,"gpu_ms":value}
            for i,(status,value) in enumerate(gpu)]
    return {"metadata":{"gpu_timer":"GL_TIMESTAMP_pair","timestamp_counter_bits":32,"elapsed_counter_bits":0,
                        "gpu_ring_full":1,"gpu_pending":1,"gpu_invalid":1,"gpu_unavailable":0},
            "frames":frames,"summary":{"gpu_ms":{"valid":2,"mean":2.5,"median":2.5,"p95":3.},
            "cpu_submit_ms":{"valid":5,"mean":2.,"median":2.,"p95":2.},
            "wall_interval_ms":{"valid":5,"mean":3.,"median":3.,"p95":3.}}}


def main():
    sample=fixture()
    verify_frames(sample,5)
    no_timer=deepcopy(sample)
    no_timer["metadata"].update(gpu_timer="unavailable",timestamp_counter_bits=0,gpu_ring_full=0,
                                gpu_pending=0,gpu_invalid=0,gpu_unavailable=5)
    no_timer["summary"]["gpu_ms"]={"valid":0,"mean":None,"median":None,"p95":None}
    for f in no_timer["frames"]:
        f.update(gpu_status="unavailable",gpu_ms=None)
    verify_frames(no_timer,5)
    # Synthetic corrupt records must fail validation even if the CPU timings look plausible.
    cases=[(no_timer["frames"][0],"gpu_ms",0.0),(sample["frames"][1],"gpu_ms",2.0),
           (sample["frames"][2],"cpu_submit_ms",float("nan")),(sample["metadata"],"gpu_pending",0),
           (sample["frames"][3],"frame",2),(sample["summary"]["gpu_ms"],"p95",2.5)]
    for record,key,value in cases:
        previous=record[key]
        record[key]=value
        try:
            verify_frames(no_timer if record is no_timer["frames"][0] else sample,5)
        except ValueError:
            pass
        else:
            raise RuntimeError(f"Synthetic CPU parser accepted corrupt field {key}")
        finally:
            record[key]=previous
    print("M6 CPU parser only: 2 synthetic valid datasets, 6 rejected corrupt records PASS")


if __name__=="__main__":
    main()
