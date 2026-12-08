#!/bin/bash
build_dir="build"
while getopts ":b:hd" opt; do
    case $opt in
        b)
            if [ -z "$OPTARG" ]; then
                echo "no build directory given, assuming \"build\""
            fi
            build_dir=$OPTARG
            ;;
        h)
            echo "use -b to provide build directory NAME"
            echo "use -h to print this help"
            exit 0;
            ;;
        \?)
            echo "Invalid option -$OPTARG"
            exit 1;
            ;;
    esac
done

build="../../../../${build_dir}"
cgdiff_exe="${build}/tools/cgdiff/cgdiff"
output_dir="${build}/tools/cgdiff/output"
mkdir -p "$output_dir"

passed=0
failed=0

groundtruth_dir="./groundtruthes"

# Compares a cgdiff JSON output against a ground truth.
# The "cgA"/"cgB" entries hold absolute, machine-specific paths and are not compared.
# Lists of strings are sorted, because cgdiff emits some of them from unordered sets.
compare_diff_output() {
  local output_file="$1"
  local groundtruth_file="$2"

  python3 - "$output_file" "$groundtruth_file" <<'PYEOF'
import json
import sys


def normalize(value):
    if isinstance(value, dict):
        return {k: normalize(v) for k, v in value.items()}
    if isinstance(value, list):
        items = [normalize(v) for v in value]
        if all(isinstance(v, str) for v in items):
            items.sort()
        return items
    return value


def load(path):
    with open(path) as f:
        data = json.load(f)
    data.pop("cgA", None)
    data.pop("cgB", None)
    return normalize(data)


actual = load(sys.argv[1])
expected = load(sys.argv[2])
if actual != expected:
    print("\n  expected: " + json.dumps(expected, sort_keys=True), file=sys.stderr)
    print("  actual:   " + json.dumps(actual, sort_keys=True), file=sys.stderr)
    sys.exit(1)
PYEOF
}

# Param 1, 2: the graphs to compare
# Param 3: the expected cgdiff exit code
# Param 4: cgdiff flags
# Param 5: name of the ground truth in $groundtruth_dir, without the .json extension
run_cgdiff_test() {
  local fileA="$1"
  local fileB="$2"
  local expected_exit_code="$3"
  local flags="$4"
  local groundtruth="${groundtruth_dir}/$5.json"

  local testname="$(basename "$fileA")_vs_$(basename "$fileB")"
  # Named after the ground truth, so runs of the same pair with different flags do not overwrite each other
  local output_file="${output_dir}/$5.json"

  echo -n "Running $testname $flags ... "

  if [ ! -f "$groundtruth" ]; then
      echo "FAILED (ground truth $groundtruth not found)"
      ((failed++))
      return
  fi

  # Run cgdiff and capture diff output
  if $cgdiff_exe $flags "$fileA" "$fileB" --emit-diff-on-success -o "$output_file" &>/dev/null; then
      actual_exit_code=0
  else
      actual_exit_code=$?
  fi

  # Check exit code
  if [ "$actual_exit_code" -ne "$expected_exit_code" ]; then
      echo "FAILED (wrong exit code: got $actual_exit_code, expected $expected_exit_code)"
      ((failed++))
      return
  fi

  if compare_diff_output "$output_file" "$groundtruth"; then
      echo "PASSED"
      ((passed++))
  else
      echo "FAILED (diff mismatch)"
      ((failed++))
  fi
}

# ---------------------------
# Test cases
# ---------------------------

run_cgdiff_test ./input/cgA_basic.mcg ./input/cgB_basic.mcg 1 " " node_missing
run_cgdiff_test ./input/cgA_basic.mcg ./input/cgC_basic.mcg 1 " " edge_missing
run_cgdiff_test ./input/cgA_basic.mcg ./input/cgC_basic.mcg 0 "--ignore-edges" edge_missing_flag
run_cgdiff_test ./input/cgA_basic.mcg ./input/cgD_basic.mcg 1 " " body_different
run_cgdiff_test ./input/cgA_basic.mcg ./input/cgD_basic.mcg 0 "--ignore-hasBody" body_different_flag
run_cgdiff_test ./input/cgA_basic.mcg ./input/cgE_basic.mcg 1 " " edge_different
run_cgdiff_test ./input/cgA_basic.mcg ./input/cgE_basic.mcg 0 "--ignore-edges" edge_different_flag

run_cgdiff_test ./input/cgA_metadata.mcg ./input/cgA_basic.mcg 1 " " metadata_missing
run_cgdiff_test ./input/cgA_metadata.mcg ./input/cgA_basic.mcg 0 "--ignore-md" metadata_missing_flag
run_cgdiff_test ./input/cgA_metadata.mcg ./input/cgB_metadata.mcg 1 " " metadata_different
run_cgdiff_test ./input/cgA_metadata.mcg ./input/cgB_metadata.mcg 0 "--ignore-md" metadata_different_flag

run_cgdiff_test ./input/cgA_global_md.mcg ./input/cgC_no_global_md.mcg 1 " " global_md_missing
run_cgdiff_test ./input/cgA_global_md.mcg ./input/cgC_no_global_md.mcg 0 "--ignore-global-md" global_md_missing_flag
run_cgdiff_test ./input/cgA_global_md.mcg ./input/cgB_global_md.mcg 1 " " global_md_different
run_cgdiff_test ./input/cgA_global_md.mcg ./input/cgB_global_md.mcg 0 "--ignore-global-md" global_md_different_flag

run_cgdiff_test ./input/cgA_basic.mcg ./input/cgF_origin.mcg 1 " " origin_different
run_cgdiff_test ./input/cgA_basic.mcg ./input/cgF_origin.mcg 0 "--ignore-origin" origin_different_flag

# ---------------------------
# Summary
# ---------------------------

echo
echo "PASSED: $passed"
echo "FAILED: $failed"

if (( failed > 0 )); then
    exit 1
else
    exit 0
fi
