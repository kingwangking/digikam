#!/bin/bash
# bugzilla-export.sh (v4) — Full export of digiKam bugs from bugs.kde.org
# working around the 10000-row CSV limit, by sweeping ID ranges.
#
# SPDX-FileCopyrightText: 2025-2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#
# Principle: scan report numbers in SLICES (default 1000 IDs each:
# 0-999, 1000-1999, ...) up to the product's current max bug ID.
# Generic: covers the complete history, open + closed, regardless of
# version or date. Empty slices below the product's first report cost
# one request each and are skipped silently.
#
# On top of the summary CSV, option -d exports ALL properties of each
# report through the Bugzilla REST API (one JSON per slice, merged
# into a single JSONL file). COMMENTS (tedious: 1 request per bug)
# are optional with -c.
#
# Usage:
#   ./bugzilla-export.sh [-p product] [-s size] [-S start] [-o outdir] [-d] [-c] [-m]
#     -p product    Bugzilla product (default: digikam)
#     -s size       ID slice size (default: 1000)
#     -S start      first ID to consider (default: 80000; slices before the
#                   product's first report are swept but empty)
#     -o outdir     output directory (default: bugzilla-export-DATE)
#     -d            detailed export: all report properties via REST (JSONL)
#     -c            with -d: also export comments (1 request per bug,
#                   slow; ~0.3 s/bug => ~1 h for 13000 bugs)
#     -m            merge only: skip the network sweep, just merge the
#                   CSV slices already present in outdir (use -o to
#                   point at the existing directory)
#
# Output: one CSV per slice + merged-all.csv (deduplicated), and
# bugs-detail.jsonl (+ comments.jsonl) with -d/-c.
# The merge is header-agnostic: the ID is taken from the FIRST column
# whatever Bugzilla names it, empty files are skipped, so the merge
# works even if the CSV header differs from the expected one.
# Requirements: curl, python3. No login needed (public bugs + public
# REST API of bugs.kde.org).

set -euo pipefail

PRODUCT="digikam"
STEP=1000
OUTDIR=""
DETAIL=0
COMMENTS=0
MERGEONLY=0
START=80000
BASE_LIST="https://bugs.kde.org/buglist.cgi"
BASE_REST="https://bugs.kde.org/rest/bug"
# Internal Bugzilla column names for the summary CSV. Valid names as
# verified against bugs.kde.org (2026-12-18): bug_id, product,
# component, op_sys, version, bug_severity, assigned_to, bug_status,
# resolution, short_desc, changeddate, votes. "comment_count",
# "num_duplicates", "creation_ts" and "last_visit_days_ago" are NOT
# valid and get silently dropped; "opendate" is added for the
# creation date (verify it appears in the header after a run).
# If the header check at the end of the script fails, remove
# COLUMNLIST to use the account's default columns.
COLUMNLIST="bug_id,product,component,op_sys,version,bug_severity,assigned_to,bug_status,resolution,short_desc,opendate,changeddate,votes"
EXPECTED_HEADER='bug_id,"product","component","op_sys","version","bug_severity","assigned_to","bug_status","resolution","short_desc","opendate","changeddate","votes"' 

while getopts "p:s:S:o:dcmh" opt; do
  case "$opt" in
    p) PRODUCT="$OPTARG" ;;
    s) STEP="$OPTARG" ;;
    S) START="$OPTARG" ;;
    o) OUTDIR="$OPTARG" ;;
    d) DETAIL=1 ;;
    c) COMMENTS=1 ;;
    m) MERGEONLY=1 ;;
    h|*) sed -n '2,26p' "$0"; exit 1 ;;
  esac
done
shift $((OPTIND-1))

[[ -z "$OUTDIR" ]] && OUTDIR="bugzilla-export-$(date +%F)"
mkdir -p "$OUTDIR"
echo "== Bugzilla export '$PRODUCT', slice=$STEP, output: $OUTDIR =="

if (( MERGEONLY )); then
  echo "Merge-only mode: skipping the sweep."
fi

if (( ! MERGEONLY )); then

# Current max bug ID of the product via the REST API (1 request):
# this is the upper bound of the sweep. We do NOT stop on an empty
# slice: KDE bug IDs are shared across products, so early slices are
# typically empty.
MAXID=$(curl -sS --retry 3 --retry-delay 5 -G "$BASE_REST" \
     --data-urlencode "product=$PRODUCT" \
     --data-urlencode "order=bug_id DESC" \
     --data-urlencode "limit=1" \
     --data-urlencode "include_fields=id" | python3 -c \
     'import json,sys; d=json.load(sys.stdin); b=d.get("bugs",[]); print(b[0]["id"] if b else 0)')
echo "Current max ID for product '$PRODUCT': $MAXID"
[ "$MAXID" -gt 0 ] || { echo "ERROR: cannot determine the max ID (REST unavailable?)"; exit 1; }

lo=$(( (START / STEP) * STEP ))
while (( lo <= MAXID )); do
  hi=$((lo + STEP - 1))
  out="$OUTDIR/ids-${lo}-${hi}.csv"
  curl -sS --retry 3 --retry-delay 5 -G "$BASE_LIST" \
       --data-urlencode "ctype=csv" \
       --data-urlencode "product=$PRODUCT" \
       --data-urlencode "human=0" \
       --data-urlencode "no_redirect=1" \
       --data-urlencode "query_format=advanced" \
       --data-urlencode "f1=bug_id" --data-urlencode "o1=greaterthaneq" --data-urlencode "v1=$lo" \
       --data-urlencode "f2=bug_id" --data-urlencode "o2=lessthan"    --data-urlencode "v2=$hi" \
       ${COLUMNLIST:+--data-urlencode "columnlist=$COLUMNLIST"} \
       -o "$out"
  lines=$(( $(wc -l < "$out") - 1 ))
  if (( lines <= 0 )); then
    rm -f "$out"
    echo "Slice ${lo}-${hi}: empty"
  else
    echo "Slice ${lo}-${hi}: $lines reports"
    if (( lines >= 10000 )); then
      echo "WARNING: slice close to the row cap; rerun with -s $((STEP/2))." >&2
    fi
  fi
  lo=$((lo + STEP))
done
echo "Sweep finished (up to ID $MAXID)."

fi  # end of the network sweep (skipped with -m)

# Header check on the first NON-EMPTY exported CSV
first=$(awk 'END{} FNR==1 && $0 != "" {print FILENAME; exit}' "$OUTDIR"/ids-*.csv 2>/dev/null || true)
if [[ -n "$first" && "$(head -1 "$first")" != "$EXPECTED_HEADER" ]]; then
  echo "NOTE: CSV header differs from the manual exports (informational"
  echo "only, the merge is header-agnostic). Actual header:"
  head -1 "$first" | sed 's/^/  /'
fi

# CSV merge + deduplication by Bug ID
python3 - "$OUTDIR" <<'PYEOF'
import csv, glob, os, sys
outdir = sys.argv[1]
seen = {}          # bug id -> row
fieldnames = None  # header of the first non-empty slice
for f in sorted(glob.glob(os.path.join(outdir, "ids-*.csv"))):
    with open(f, newline='', encoding='utf-8') as fh:
        reader = csv.reader(fh)
        header = next(reader, None)
        if not header:
            continue                       # empty slice (beyond max ID)
        if fieldnames is None:
            fieldnames = header
        for row in reader:
            if not row:
                continue
            # ID = first column, whatever Bugzilla names it
            seen.setdefault(row[0], dict(zip(header, row)))
if fieldnames is None:
    print("ERROR: no non-empty ids-*.csv slice found in", outdir)
    sys.exit(1)
out = os.path.join(outdir, "merged-all.csv")
with open(out, "w", newline='', encoding='utf-8') as fh:
    w = csv.DictWriter(fh, fieldnames=fieldnames)
    w.writeheader()
    for bid in sorted(seen, key=lambda b: int(b) if b.isdigit() else 0):
        w.writerow(seen[bid])
print(f"CSV merge: {len(seen)} unique reports -> merged-all.csv")
with open(os.path.join(outdir, "all-ids.txt"), "w") as fh:
    fh.write("\n".join(sorted(seen, key=lambda b: int(b) if b.isdigit() else 0)))
PYEOF

# ------------------------------------------------------------------
# Detailed export: ALL properties of each report (REST).
# /rest/bug?id=<list> accepts a list of IDs per request (chunks of 100)
# and returns ALL standard fields of a report (long description, cc,
# flags, depends_on/blocks, keywords, milestones, custom fields, ...).
# COMMENTS are NOT included in that batch: Bugzilla requires
# /rest/bug/<id>/comment, one request per report => option -c.
# ------------------------------------------------------------------
if (( DETAIL )); then
  python3 - "$OUTDIR" "$BASE_REST" "$COMMENTS" <<'PYEOF'
import json, os, sys, time, urllib.request, urllib.parse
outdir, base, want_comments = sys.argv[1], sys.argv[2], sys.argv[3] == "1"
ids = [l.strip() for l in open(os.path.join(outdir, "all-ids.txt")) if l.strip()]
print(f"REST detail export: {len(ids)} reports")

def get(url, retries=3):
    for i in range(retries):
        try:
            with urllib.request.urlopen(url, timeout=60) as r:
                return json.load(r)
        except Exception:
            if i == retries - 1:
                raise
            time.sleep(5 * (i + 1))

bugs = {}
CHUNK = 100
for i in range(0, len(ids), CHUNK):
    chunk = ids[i:i+CHUNK]
    url = base + "?" + urllib.parse.urlencode({"id": ",".join(chunk),
                                               "include_fields": "_all"})
    data = get(url)
    for b in data.get("bugs", []):
        bugs[str(b["id"])] = b
    done = min(i + CHUNK, len(ids))
    print(f"  properties {done}/{len(ids)}", flush=True)

jsonl = os.path.join(outdir, "bugs-detail.jsonl")
with open(jsonl, "w", encoding="utf-8") as fh:
    for bid in ids:
        if bid in bugs:
            fh.write(json.dumps(bugs[bid], ensure_ascii=False) + "\n")
print(f"Full properties -> {jsonl}")

if want_comments:
    cfile = os.path.join(outdir, "comments.jsonl")
    with open(cfile, "w", encoding="utf-8") as fh:
        for n, bid in enumerate(ids, 1):
            try:
                data = get(f"{base}/{bid}/comment")
                comments = data.get("bugs", {}).get(bid, {}).get("comments", [])
                for c in comments:
                    fh.write(json.dumps({"id": bid, **c}, ensure_ascii=False) + "\n")
            except Exception as e:
                fh.write(json.dumps({"id": bid, "error": str(e)}, ensure_ascii=False) + "\n")
            if n % 50 == 0:
                print(f"  comments {n}/{len(ids)}", flush=True)
    print(f"Comments -> {cfile}")
PYEOF
fi

echo "Done: $OUTDIR/merged-all.csv (+ bugs-detail.jsonl / comments.jsonl if requested)."
