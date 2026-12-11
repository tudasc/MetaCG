cgcollectorExe=cgcollector2
testerExe=cgdiff
# fileProperties and node origins contain absolute, machine-specific paths, so they are not compared
testerArgs="--ignore-md-key=fileProperties --ignore-origin"
cgmergeExe=cgmerge2
cgformatExe=cgformat
build_dir=build # may be changed with opt 'b'


WORKDIR=$(mktemp -d "$(pwd)/run_XXXXXX")
LOGDIR="$WORKDIR/log"
mkdir -p "$LOGDIR"

# Function to invoke the CGCollector with file format version 2 to a target source code
# Param 1: The relative path name to the test case.
# Param 2: Parameter to steer certain features on / off
function applyFileFormatTwoToSingleTU {
  testCaseFile=$1
  addFlags=$2
  fail=0

  # Set up the different data files, we need:
  # - The test case
  # - The groundtruth data for reconciling the CG constructed by MetaCG
  tfile=$testCaseFile
  rel=${testCaseFile#./}
  gfile="$WORKDIR/${rel/cpp/ipcg}"
  mkdir -p "$(dirname "$gfile")"
  tgt=${testCaseFile/cpp/gtmcg}

  $cgcollectorExe ${addFlags} $tfile --cg-file=$gfile --extra-arg=-std=c++17 -- >> $LOGDIR/testrun.log 2>&1

  cat $gfile | python3 -m json.tool > ${gfile}_
  mv ${gfile}_ ${gfile}

  $testerExe ${testerArgs} $tgt $gfile >> $LOGDIR/testrun.log 2>&1

  if [ $? -ne 0 ]; then
    echo "Failure for file: $gfile. Keeping generated file for inspection"
    fail=$((fail + 1))
  else
    #echo "Success for file: $gfile. Deleting generated file"
    rm $gfile
  fi

  return $fail
}

function applyFileFormatTwoToMultiTU {
  fail=0
  tc=$1
  taFile=${tc}_a.cpp
  tbFile=${tc}_b.cpp

  # Result files
  rel=${taFile#./}
  ipcgTaFile="$WORKDIR/${rel/cpp/ipcg}"
  mkdir -p "$(dirname "$ipcgTaFile")"

  rel=${tbFile#./}
  ipcgTbFile="$WORKDIR/${rel/cpp/ipcg}"
  mkdir -p "$(dirname "$ipcgTbFile")"

  # Groundtruth files
  gtaFile="${taFile/cpp/gtmcg}"
  gtbFile="${tbFile/cpp/gtmcg}"
  gtCombFile="${tc}_combined.gtmcg"

  # Translation-unit-local
  # TODO: Ground truths currently only include numStatements metadata. Tests for old cgcollector also have fileProperties.
  #       What should be the general MD set tested here?
  #
  $cgcollectorExe --NumStatements --OverrideMD --whole-program ./input/multiTU/$taFile --cg-file=$ipcgTaFile -- >> $LOGDIR/testrun.log 2>&1
  $cgcollectorExe --NumStatements --OverrideMD --whole-program ./input/multiTU/$tbFile --cg-file=$ipcgTbFile -- >> $LOGDIR/testrun.log 2>&1

  cat ${ipcgTaFile} | python3 -m json.tool > ${ipcgTaFile}_
  mv ${ipcgTaFile}_ ${ipcgTaFile}
  cat ${ipcgTbFile} | python3 -m json.tool > ${ipcgTbFile}_
  mv ${ipcgTbFile}_ ${ipcgTbFile}

  $testerExe ${testerArgs} ${ipcgTaFile} ./input/multiTU/${gtaFile} >> $LOGDIR/testrun.log 2>&1
  aErr=$?
  $testerExe ${testerArgs} ${ipcgTbFile} ./input/multiTU/${gtbFile} >> $LOGDIR/testrun.log 2>&1
  bErr=$?


  rel_tc=${tc#./}
  combFile="$WORKDIR/${rel_tc}_combined.ipcg"
  mkdir -p "$(dirname "$combFile")"

  echo "null" > ${combFile}

  ${cgmergeExe} ${combFile} ${ipcgTaFile} ${ipcgTbFile} >> $LOGDIR/testrun.log 2>&1
  mErr=$?

  cat ${combFile} | python3 -m json.tool > ${combFile}_
  mv ${combFile}_ ${combFile}

  ${testerExe} ${testerArgs} ${combFile} ./input/multiTU/${gtCombFile} >> $LOGDIR/testrun.log 2>&1
  cErr=$?

  echo "$aErr or $bErr or $mErr or $cErr"

  if [[ ${aErr} -ne 0 || ${bErr} -ne 0 || ${mErr} -ne 0 || ${cErr} -ne 0 ]]; then
    echo "Failure for file: $combFile. Keeping generated file for inspection"
    mv ${combFile} $LOGDIR
    mv ${ipcgTaFile} $LOGDIR
    mv ${ipcgTbFile} $LOGDIR

    fail=$((fail + 1))
  else
    #echo "Success for file: $combFile. Deleting generated file"
    rm $combFile ${ipcgTaFile} ${ipcgTbFile}
  fi
  return $fail
}

while getopts ":b:h" opt; do
  case $opt in
    b)
      if [ -z $OPTARG ]; then
        echo "no build directory given, assuming \"build\""
      fi
      build_dir=$OPTARG
      ;;
    h)
      echo "use -b to provide a build directory NAME"
      echo "use -h to print this help"
      exit 0
      ;;
    \?)
      echo "Invalid option -$OPTARG"
      exit 1
      ;;
  esac
done


type -P $testerExe > /dev/null 2>&1
if [[ $? -eq 1 ]]; then
  echo "The CGDiff binary (cgdiff) could not be found in path, testing with relative path."
  stat ${PWD}/../../../${build_dir}/tools/cgdiff/cgdiff >> $LOGDIR/testrun.log 2>&1
  if [ $? -eq 1 ]; then
    echo "The file cgdiff seems also non-present in ../../../${build_dir}/tools/cgdiff/cgdiff. Aborting test. Failure! Please build the tester first."
    exit 1
  else
    testerExe=${PWD}/../../../${build_dir}/tools/cgdiff/cgdiff
  fi
fi


type -P $cgcollectorExe > /dev/null 2>&1
if [[ $? -eq 1 ]]; then
  echo "No cgcollector2 in PATH. Trying relative path ../../../${build_dir}/tools/cgcollector2/"

  stat ${PWD}/../../../${build_dir}/tools/cgcollector2/cgcollector2 >> $LOGDIR/testrun.log 2>&1
  if [ $? -eq 1 ]; then
    echo "The file seems also non-present in ../../../${build_dir}/tools/cgcollector2/ Aborting test. Failure! Please build the collector first."
    exit 1
  else
    cgcollectorExe=${PWD}/../../../${build_dir}/tools/cgcollector2/cgcollector2
  fi
fi

type -P $cgmergeExe > /dev/null 2>&1
if [[ $? -eq 1 ]]; then
  echo "No cgmerge2 in PATH. Trying relative path ../${build_dir}/test"
  stat ${PWD}/../../../${build_dir}/tools/cgmerge2/cgmerge2 >> $LOGDIR/testrun.log 2>&1
  if [ $? -eq 1 ]; then
    echo "The file seems also non-present in ../../../${build_dir}/tools/cgmerge2/. Aborting test. Failure! Please build the collector first."
    exit 1
  else
    cgmergeExe=${PWD}/../../../${build_dir}/tools/cgmerge2/cgmerge2
  fi
fi

type -P $cgformatExe > /dev/null 2>&1
if [[ $? -eq 1 ]]; then
  echo "No cgformat in PATH. Trying relative path ../../../${build_dir}/tools/cgformat/"
  stat ${PWD}/../../../${build_dir}/tools/cgformat/cgformat >> $LOGDIR/testrun.log 2>&1
  if [ $? -eq 1 ]; then
    echo "The file seems also non-present in ../../../${build_dir}/tools/cgformat/. Aborting test. Failure! Please build cgformat first."
    exit 1
  else
    cgformatExe=${PWD}/../../../${build_dir}/tools/cgformat/cgformat
  fi
fi

# The cgcollector2 metadata library is built next to cgcollector2. cgformat needs it to read the cgcollector2 metadata.
cgcollectorMetadataLib="$(dirname "$(type -P "$cgcollectorExe")")/libcgcollector2-metadata.so"

sfails=0

# Multi-file tests
multiTests=(0042 0043 0044 0050 0053 0060)

echo " --- Running single file tests [file format version 2.0]---"
echo " --- Running basic tests ---"
testGlob="./input/singleTU/*.cpp"


for tc in ${testGlob}; do
  echo "Running test ${tc}"
  applyFileFormatTwoToSingleTU ${tc} "--whole-program --NumStatements"
  fail=$?
  sfails=$((sfails + fail))
done
echo "Single file test failures: $sfails"

# Single File and full Ctor/Dtor coverage
echo -e "\n --- Running single file full ctor/dtor tests ---"
testGlob="./input/allCtorDtor/*.cpp"
for tc in ${testGlob}; do
  echo "Running test ${tc}"
  #we need to capture implicits here, as some calls are to implicit constructors/destructors
  applyFileFormatTwoToSingleTU ${tc} "--capture-ctors-dtors --capture-new-delete-calls --capture-implicits --infer-ctors-dtors --whole-program --prune --NumStatements"
  fail=$?
  sfails=$((sfails + fail))
done
echo "Single file test failures: $sfails"

# Single File and for CXXRecordCalls
echo -e "\n --- Running single file CXXRecord call tests ---"
testGlob="./input/cxxRecordCalls/*.cpp"
for tc in ${testGlob}; do
  echo "Running test ${tc}"
  #we need to capture implicits here, as some calls are to implicit constructors/destructors
  applyFileFormatTwoToSingleTU ${tc} "--capture-ctors-dtors --capture-new-delete-calls --capture-implicits --prune --infer-ctors-dtors --whole-program"
  fail=$?
  sfails=$((sfails + fail))
done
echo "Single file test failures: $sfails"


# Single File and functionPointers
echo -e "\n --- Running single file functionPointers tests ---"
testGlob="./input/functionPointers/*.cpp"
for tc in ${testGlob}; do
  echo "Running test ${tc}"
  applyFileFormatTwoToSingleTU ${tc} "--whole-program --NumStatements"
  fail=$?
  sfails=$((sfails + fail))
done
echo "Single file test failures: $sfails"



# Single File metaCollectors
echo -e "\n --- Running single file metaCollectors tests ---"
testGlob="./input/metaCollectors/numStatements/*.cpp"
for tc in ${testGlob}; do
  echo "Running test ${tc}"
  applyFileFormatTwoToSingleTU ${tc}  "--whole-program --NumStatements"
  fail=$?
  sfails=$((sfails + fail))
done

echo "Single file test failures: $sfails"

# Single File virtualCalls
echo -e "\n --- Running single file virtualCalls tests ---"
testGlob="./input/virtualCalls/*.cpp"
for tc in ${testGlob}; do
  echo "Running test ${tc}"
  applyFileFormatTwoToSingleTU ${tc} "--whole-program --capture-ctors-dtors --NumStatements --OverrideMD"
  fail=$?
  sfails=$((sfails + fail))
done
echo "Single file test failures: $sfails"


# Multi File
mfails=0
echo -e "\n --- Running multi file tests ---"
for tc in "${multiTests[@]}"; do
  echo "Running test ${tc}"
  applyFileFormatTwoToMultiTU ${tc} ""
  fail=$?
  mfails=$((mfails + fail))
done
echo "Multi file test failures: $mfails"

echo -e "\n --- Running format V4 origin tests"

ofails=0
testGlob="./input/origins/*.cpp"
for tc in ${testGlob}; do
  echo "Running test ${tc}"
  $cgcollectorExe --metacg-format-version=4 ${tc} >> $LOGDIR/testrun.log 2>&1
  outputFile=$(dirname ${tc})/$(basename ${tc} .cpp)
  #Modify path prefixes to match execution environment agnostic ground truth files
  prefix=$(pwd | sed 's#^/##; s#/$##')
  LD_PRELOAD="$cgcollectorMetadataLib" $cgformatExe --apply --origin_prefix="..." --origin_prefix_to_replace=$prefix $outputFile.mcg >> $LOGDIR/testrun.log 2>&1
  $testerExe $outputFile.mcg $outputFile.gtmcg >> $LOGDIR/testrun.log 2>&1
  if [ $? -ne 0 ]; then
    echo "Failure for file: $tc. Keeping generated file for inspection"
    ofails=$((ofails + 1))
  else
    rm $outputFile.mcg
  fi
done
echo "Origin test failures: $ofails"

tfails=$((sfails+mfails+ofails))
echo -e "$tfails failures occured when running tests"
#Clean up empty directories in run dir
find "$WORKDIR" -type d -empty it -delete
exit $tfails
