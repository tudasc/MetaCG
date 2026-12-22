#!/usr/bin/env python3
#
# File: TargetCollector.py
# This utility script allows to generate the whole-program call-graph for a given cmake target
# Script Version: 0.7.0
# License: Part of the MetaCG project. Licensed under BSD 3 clause license. See LICENSE.txt file at
# https://github.com/tudasc/metacg/LICENSE.txt
#

import argparse
import pathlib
import shlex
import sys
import subprocess
import os
import json
from typing import Any, TypeAlias
Json: TypeAlias = dict[str, Any]
from functools import partial
from multiprocessing import Pool




# A wrapper function to allow thread pooling
# as cgcollector does not terminate on every input file,
# we allow for timeouts to happen, and inform the user,
# which cgcollector invocation timed out after how many seconds
def collector(command: tuple[int, list[str]], outStream: int | None, errStream: int | None) -> tuple[str, str]:
    timeout, arguments = command
    ipcg: str = arguments[arguments.index("--output") + 1]
    try:
        result = subprocess.run(arguments, timeout=timeout, stdout=outStream, stderr=errStream)
    except subprocess.TimeoutExpired:
        status = "timeout"
    else:
        if result.returncode == 0:
            status = "ok"
        elif result.returncode == -137: #137 is sigkill exit code
            status = f"killed with {result.returncode} (likely OOM)"
        else :
            status = f"failed with {result.returncode}"
    return ipcg, status


# checks whether the user-given cmake arguments already name a source directory,
# either via -S or as a positional path, skipping the values of options that take a separate argument
def specifiesSourceDirectory(cmakeArguments: list[str]) -> bool:
    optionsWithValue: set[str] = {"-S", "-B", "-G", "-T", "-A", "-C", "-D", "-U"}
    skipNext: bool = False
    for argument in cmakeArguments:
        if skipNext:
            skipNext = False
        elif argument.startswith("-S") or not argument.startswith("-"):
            return True
        elif argument in optionsWithValue:
            skipNext = True
    return False

def generateAPI(buildDirectory: str, sourceDirectory: str | None, cmakeArgs: str,
                outStream: int | None, errStream: int | None) -> None:
    userCmakeArguments: list[str] = shlex.split(cmakeArgs)
    sourceInCmakeArguments: bool = specifiesSourceDirectory(userCmakeArguments)
    if sourceDirectory is not None and sourceInCmakeArguments:
        print("A source directory is given both via --source-directory and in --cmake-args, please give only one")
        exit(1)

    # cmake is run from the current working directory, so relative paths in the cmake arguments
    # are resolved the same way as the paths given to this script
    cmake_command: list[str] = ["cmake", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"]
    if sourceDirectory is not None:
        # configure the build directory from the given source directory, it may not have been configured before
        cmake_command += ["-S", sourceDirectory, "-B", buildDirectory] + userCmakeArguments
    elif sourceInCmakeArguments:
        cmake_command += ["-B", buildDirectory] + userCmakeArguments
    elif os.path.isfile(os.path.join(buildDirectory, "CMakeCache.txt")):
        # without a source directory, we re-run cmake on the already configured build directory
        cmake_command += userCmakeArguments + [buildDirectory]
    else:
        print(f"Build directory \"{buildDirectory}\" is not configured, "
              "pass the project's source directory with --source-directory to configure it")
        exit(1)

    # cmake's API communicates over files and directories,
    # create the request before running cmake, so it generates the answers
    os.makedirs(buildDirectory + "/.cmake/api/v1/query/", exist_ok=True)
    open(buildDirectory + "/.cmake/api/v1/query/codemodel-v2", "a").close()
    # we might need to pass additional parameters to cmake to match the original compile
    print(shlex.join(cmake_command))
    result = subprocess.run(cmake_command, stdout=outStream, stderr=errStream)
    if result.returncode != 0:
        hint: str = "" if errStream is None else ", rerun with -v to see its error output"
        print(f"cmake failed with exit code {result.returncode}{hint}")
        exit(1)

def loadTargetDescription(cmakeJsonTarget: Json, buildDirectory:str) -> Json:
    with open(buildDirectory + "/.cmake/api/v1/reply/" + cmakeJsonTarget["jsonFile"], 'r') as targetDescription:
        return json.load(targetDescription)

def getSources(cmakeJsonTarget: Json, sourceRoot:str, buildDirectory:str) -> tuple[list[str], list[str]]:
    jsonTargetDescription: Json = loadTargetDescription(cmakeJsonTarget,buildDirectory)

    # get the include flags of all compile groups, keeping their order and whether they are system includes,
    # so that warnings from e.g. LLVM headers stay suppressed (interface libraries have no compile groups)
    includeFlags: list[str] = list(dict.fromkeys(
        ("-isystem" if include.get("isSystem", False) else "-I") + include["path"]
        for compileGroup in jsonTargetDescription.get("compileGroups", [])
        for include in compileGroup.get("includes", [])))

    # only sources that are actually compiled are of interest, headers are included anyway
    # source paths are relative to the top level source directory, unless they lie outside of it
    sourcePaths: list[str] = [str(pathlib.Path(sourceRoot) / source["path"])
                              for source in jsonTargetDescription["sources"] if "compileGroupIndex" in source]
    return includeFlags, sourcePaths

def getDependencyTargets(cmakeJsonTarget: Json, allCmakeTargets: list[Json], buildDirectory:str ) -> list[Json]:
    jsonTargetDescription: Json = loadTargetDescription(cmakeJsonTarget,buildDirectory)
    if "dependencies" not in jsonTargetDescription:
        return []
    dependencyIds = [dependency["id"] for dependency in jsonTargetDescription["dependencies"]]
    return [target for target in allCmakeTargets if target["id"] in dependencyIds]


def getAllTargets(buildDirectory:str) -> tuple[list[Json],str]:

    # Find the most up-to-date reply
    reply_dir: pathlib.Path = pathlib.Path(buildDirectory + "/.cmake/api/v1/reply")
    index_files: list[pathlib.Path] = list(reply_dir.glob("index-*.json"))
    if not index_files:
        print(f"No cmake file API reply found in \"{buildDirectory}\", "
              "generate it first with -g api or -g both")
        exit(1)
    index_path: pathlib.Path = max(index_files)

    with index_path.open() as f:
        index = json.load(f)

    # Find the codemodel-v2 file
    codemodel_ref = index["reply"]["codemodel-v2"]
    codemodel_path = index_path.parent / codemodel_ref["jsonFile"]

    with codemodel_path.open() as f:
        codemodel = json.load(f)

    allCmakeTargets: list[Json] = codemodel["configurations"][0]["targets"]
    sourceRoot: str = codemodel["paths"]["source"]
    return allCmakeTargets, sourceRoot


def parseArgs():
    # Setup command line parsing
    # use -h to get pretty list
    parser: argparse.ArgumentParser = argparse.ArgumentParser(
        description='Generate Target specific callgraphs via cmake-file api')
    parser.add_argument('-g', '--generate',
                        help='Choose whether to generate the api files, the graph, or both',
                        required=False,
                        choices=["api", "graph", "both"], default="both")
    parser.add_argument('-b', '--build-directory', type=str, metavar="<path>", default=".",
                        help="The path to the cmake-build root folder", required=False)
    parser.add_argument('-s', '--source-directory', type=str, metavar="<path>", default=None,
                        help="The path to the project's source folder, needed if the build folder is not configured yet",
                        required=False)
    parser.add_argument('-c', '--cgcollector', metavar='<path/bin>', type=str, help='the path to the cgcollector tool',
                        default="cgcollector2",
                        required=False)
    parser.add_argument('-j', '--jobs', metavar='<int>',
                        help='number of parallel cgcollectors allowed to run',
                        required=False, type=int, default=1)
    parser.add_argument('-w', '--wallclock-timeout', metavar="<int>", type=int,
                        help="The time in seconds cg collector is allowed to run before being terminated", default=120)
    parser.add_argument('-m', '--cgmerge', metavar='<path/bin>', type=str, default="cgmerge2",
                        help='the path to the cgmerge tool', required=False)
    parser.add_argument('--merge-args', metavar="<list>", default="", type=str, required=False,
                        help='pipe args to cgmerge, e.g. --merge-args="--merge-policy name-and-origin" '
                             '(use "=", as the value starts with a dash)')
    parser.add_argument('-e', '--collector-args', metavar="<list>", default="", help='pipe args to clang extra-arg',
                        type=str,
                        required=False)
    parser.add_argument('-a', '--cmake-args', metavar="<list>", help='pipe args to cmake', default="", type=str,
                        required=False)
    parser.add_argument('-o', '--output', metavar="<str>", default="wholeProgramCG.mcg", type=str,
                        help='The name of the output file',
                        required=False)
    parser.add_argument('-t', '--target', metavar="<str>", type=str,
                        help='The target name for which to generate the callgraph',
                        required=False)
    parser.add_argument('-r', '--recursive', help='Also collect dependency targets', required=False,
                        action="store_true")
    parser.add_argument('--ci-concurrent-suffix', metavar="<str>", type=str,
                        help='Suffix appended to output filename in concurrent CI runs', required=False, default="")
    parser.add_argument('-l', '--list-targets', help='List all available targets to extract', required=False ,action="store_true")
    parser.add_argument('-v', '--verbose', help='Print subprocess err-outputs', required=False ,action="store_true")
    parser.add_argument('-vv', '--very-verbose', help='Print subprocess std-outputs', required=False ,action="store_true")

    # the completion request is handled before parsing, as argparse mangles values like "--",
    # and the remaining command line does not need to be valid while the user is still typing it
    completionPrefix: str = "--completion="
    for argument in sys.argv[1:]:
        if argument.startswith(completionPrefix):
            partial = argument[len(completionPrefix):]
            # prints all options the partial word is a prefix of, one per line, for use by the shell completion script
            # both short and long options are matched, so "-v" yields "-v" and "-vv", and "--ver" yields the long verbose options
            # if nothing matches literally, leading dashes are ignored, so "-ver" still matches "--verbose"
            options: list[str] = [option for action in parser._actions for option in action.option_strings]
            matches: list[str] = [option for option in options if option.startswith(partial)]
            if not matches:
                name: str = partial.lstrip("-")
                matches = [option for option in options if option.startswith("--") and option[2:].startswith(name)]
            for option in matches:
                print(option)
            exit()

    # parse all arguments after the first one, as this is the name we got called by
    return parser.parse_args(sys.argv[1:])

def main():
    parserObject = parseArgs()


    # subprocess output is discarded, unless the user asks for it (None inherits our own streams)
    outStream: int | None = None if parserObject.very_verbose else subprocess.DEVNULL
    errStream: int | None = None if parserObject.verbose or parserObject.very_verbose else subprocess.DEVNULL

    if parserObject.list_targets:
        if parserObject.generate in ['api', 'both']:
            generateAPI(parserObject.build_directory,parserObject.source_directory,parserObject.cmake_args,outStream,errStream)
        print([t["name"] for t in getAllTargets(parserObject.build_directory)[0]])
        exit()

    # if we want to generate a new api query file (or do both)
    if parserObject.generate in ['api', 'both']:
        generateAPI(parserObject.build_directory,parserObject.source_directory,parserObject.cmake_args,outStream,errStream)
    # if we want to generate a graph for the target
    if parserObject.generate in ['graph', 'both']:
        [allCmakeTargets, sourceRoot] = getAllTargets(parserObject.build_directory)

        # we need to find the answer file for our target
        # for this, we list all targets, and find ours, via its name
        targetFileList: list[Json] = [t for t in allCmakeTargets if t["name"] == parserObject.target]
        if len(targetFileList) == 0:
            print("Could not find target: \""+ parserObject.target+"\" in cmake targets list")
            exit(1)

        target: Json = targetFileList[0]
        collectedTargets: list[Json] = [target]

        if parserObject.recursive:
            # every target is only collected once, even if multiple targets depend on it
            visitedIds: set[str] = {target["id"]}
            worklist: list[Json] = getDependencyTargets(target,allCmakeTargets,parserObject.build_directory)
            while worklist:
                dependency: Json = worklist.pop(0)
                if dependency["id"] in visitedIds:
                    continue
                visitedIds.add(dependency["id"])
                collectedTargets.append(dependency)
                worklist += getDependencyTargets(dependency,allCmakeTargets,parserObject.build_directory)

        # if a compile commands database exists, it provides the exact flags of the original compile
        # otherwise, we need to pass the include-directories to our tools
        useCompileDatabase: bool = os.path.isfile(os.path.join(parserObject.build_directory, "compile_commands.json"))
        if not useCompileDatabase:
            print("No compile_commands.json found in build directory, passing include directories instead")

        # if the user wants to pass any other arguments, we pipe them along
        userArguments: list[str] = [f'{i}' for i in shlex.split(parserObject.collector_args)]

        commands: list[tuple[int, list[str]]] = []
        tempMCGs: list[str] = []
        for collectedTarget in collectedTargets:
            includeFlags, sourceFiles = getSources(collectedTarget,sourceRoot,parserObject.build_directory)
            if useCompileDatabase:
                toolArguments = ["-p", parserObject.build_directory]
            else:
                toolArguments = [f'--extra-arg={flag}' for flag in includeFlags]

            # generate a separate cgcollector command for each source
            for sourceFile in sourceFiles:
                mcg: str = sourceFile + parserObject.ci_concurrent_suffix + '.mcg'
                if mcg in tempMCGs:
                    continue
                tempMCGs.append(mcg)
                commands.append((parserObject.wallclock_timeout,
                                 [parserObject.cgcollector] + toolArguments + userArguments + ["--output", mcg, sourceFile]))

        if(len(commands)==0):
            print(f"No cgs to collect for target: {parserObject.target}")
            exit()

        # use a thread pool to run all commands in parallel (w.r.t pool-size)
        print(f"Now collecting cg from {len(commands)} files")
        returns: list[tuple[str, str]] = []
        with Pool(parserObject.jobs) as p:
            for finished, (mcg, status) in enumerate(p.imap_unordered(partial(collector, outStream=outStream, errStream=errStream), commands), start=1):
                returns.append((mcg,status))
                print(f"\r{finished}/{len(commands)}", end="", flush=True)
        print()

        for (mcg , status) in returns :
            if status != "ok" :
                print(f"Failed to produce CG for {mcg}: {status}")

        # merge all mcg graphs of all targets into one whole-program graph,
        # skipping graphs that were not created, e.g. due to a timeout
        createdMGCs: list[str] = [mcg for mcg in tempMCGs if os.path.isfile(mcg)]
        print(f"Merging collected cgs into {parserObject.output}")
        environment=os.environ.copy()
        environment["OMP_NUM_THREADS"]=str(parserObject.jobs)
        # options go before the positional output and input files
        mergeArguments: list[str] = shlex.split(parserObject.merge_args)
        subprocess.run([parserObject.cgmerge] + mergeArguments + [parserObject.output] + createdMGCs,stdout=outStream,stderr=errStream, env=environment)


if __name__ == '__main__':
    main()
