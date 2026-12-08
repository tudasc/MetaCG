## Testcase overview

Ground truths live in `../groundtruthes/`. Their `cgA`/`cgB` paths are not compared.

| Testcase                           | Description         | Flags                | Notes                         | Differs? | groundtruth file              |
| ---------------------------------- | ------------------- | -------------------- | ----------------------------- | -------- | ----------------------------- |
| cgA_basic vs. cgB_basic            | node missing        | none                 | "bar" missing in B            | yes      | node_missing.json             |
| cgA_basic vs. cgC_basic            | edge missing        | none                 | edge main -> foo missing in C | yes      | edge_missing.json             |
| cgA_basic vs. cgC_basic            | edge missing        | `--ignore-edges`     | edge main -> foo missing in C | no       | edge_missing_flag.json        |
| cgA_basic vs. cgD_basic            | body different      | none                 | bar.hasBody = false in D      | yes      | body_different.json           |
| cgA_basic vs. cgD_basic            | body different      | `--ignore-hasBody`   | bar.hasBody = false in D      | no       | body_different_flag.json      |
| cgA_basic vs. cgE_basic            | edge different      | none                 | edges different               | yes      | edge_different.json           |
| cgA_basic vs. cgE_basic            | edge different      | `--ignore-edges`     | edges different               | no       | edge_different_flag.json      |
|                                    |                     |                      |                               |          |                               |
| cgA_metadata vs. cgA_basic         | metadata missing    | none                 | metadata missing in cgA_basic | yes      | metadata_missing.json         |
| cgA_metadata vs. cgA_basic         | metadata missing    | `--ignore-md`        | metadata missing in cgA_basic | no       | metadata_missing_flag.json    |
| cgA_metadata vs. cgB_metadata      | metadata different  | none                 | metadata different            | yes      | metadata_different.json       |
| cgA_metadata vs. cgB_metadata      | metadata different  | `--ignore-md`        | metadata different            | no       | metadata_different_flag.json  |
|                                    |                     |                      |                               |          |                               |
| cgA_global_md vs. cgC_no_global_md | global md missing   | none                 | global md missing in C        | yes      | global_md_missing.json        |
| cgA_global_md vs. cgC_no_global_md | global md missing   | `--ignore-global-md` | global md missing in C        | no       | global_md_missing_flag.json   |
| cgA_global_md vs. cgB_global_md    | global md different | none                 | global md different           | yes      | global_md_different.json      |
| cgA_global_md vs. cgB_global_md    | global md different | `--ignore-global-md` | global md different           | no       | global_md_different_flag.json |
|                                    |                     |                      |                               |          |                               |
| cgA_basic vs. cgF_origin           | origin different    | none                 | foo.cpp / null origin in F    | yes      | origin_different.json         |
| cgA_basic vs. cgF_origin           | origin different    | `--ignore-origin`    | foo.cpp / null origin in F    | no       | origin_different_flag.json    |
