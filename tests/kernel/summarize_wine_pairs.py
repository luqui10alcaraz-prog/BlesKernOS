#!/usr/bin/env python3
"""Aggregate explicitly paired Wine startup runs without hiding failed attempts."""
import argparse
import json
import statistics
from pathlib import Path
from compare_wine_io import compare, load

PAIR_VARIATIONS = {
    "kernel": {"kernel_sha256", "kernel_elf_sha256"},
    "base_image_sha256": {"base_image_sha256"},
}


def summarize(pairs, vary="kernel"):
    if not pairs:
        raise ValueError("at least one pair required")
    required_differences = PAIR_VARIATIONS[vary]
    seen=set()
    configs={}
    accepted=[]
    rejected=[]
    for control,candidate in pairs:
        for folder in (control,candidate):
            key=folder.resolve()
            if key in seen:
                raise ValueError("duplicate run: "+str(folder))
            seen.add(key)
        row={"control":str(control),"candidate":str(candidate)}
        errors=[]
        for label,folder in (("control",control),("candidate",candidate)):
            try:
                config,metrics=load(folder)
            except (OSError,KeyError,ValueError) as exc:
                errors.append({"side":label,"error":str(exc)})
                continue
            if label in configs and config!=configs[label]:
                raise ValueError("configuration changed across "+label+" repetitions")
            configs[label]=config
        if errors:
            row["errors"]=errors
            rejected.append(row)
            continue
        report=compare(control,candidate,[vary])
        if set(report["declared_differences"]) != required_differences:
            raise ValueError("expected distinct " + ", ".join(sorted(required_differences))
                             + " on every pair")
        row["metrics"]=report["metrics"]
        accepted.append(row)
    summary={}
    if accepted:
        for key in accepted[0]["metrics"]:
            rows=[r["metrics"][key] for r in accepted]
            c=[r["control"] for r in rows]
            t=[r["candidate"] for r in rows]
            delta=[r["delta"] for r in rows]
            medc=statistics.median(c)
            medt=statistics.median(t)
            summary[key]={"control_median":medc,"candidate_median":medt,
                          "control_range":[min(c),max(c)],"candidate_range":[min(t),max(t)],
                          "paired_delta_median":statistics.median(delta),
                          "paired_delta_range":[min(delta),max(delta)],
                          "median_ratio_percent":round((medt-medc)*100/medc,2) if medc else None,
                          "candidate_lower_count":sum(v<0 for v in delta)}
    return {"attempted_pairs":len(pairs),"valid_pairs":len(accepted),
            "rejected_pairs":rejected,"pairs":accepted,"metrics":summary,
            "configuration":configs,"varied":vary,
            "limitations":["Failed or incomplete pairs excluded from numeric summaries, retained in rejected_pairs.",
                           "Recorded configuration does not prove identical host load or unrecorded diagnostic options.",
                           "Medians and ranges describe observations only, not significance or guaranteed speedup."]}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--pair",nargs=2,type=Path,action="append",required=True,metavar=("CONTROL","CANDIDATE"))
    p.add_argument("--vary", choices=tuple(PAIR_VARIATIONS), default="kernel",
                   help="expected difference between every control/candidate pair")
    p.add_argument("--output",type=Path)
    a=p.parse_args()
    try:
        report=summarize(a.pair, vary=a.vary)
    except (OSError,KeyError,ValueError) as exc:
        p.error(str(exc))
    body=json.dumps(report,indent=2)+"\n"
    if a.output:
        with a.output.open("x",encoding="utf-8") as f:f.write(body)
    print(body,end="")
    return 0 if report["valid_pairs"]==report["attempted_pairs"] else 2
if __name__=="__main__":raise SystemExit(main())
