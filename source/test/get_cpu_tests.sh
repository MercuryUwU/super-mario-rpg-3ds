#!/bin/bash
# first ~1.2 MB (some hundred cases) of each native-mode 65816 test file from SingleStepTests
O=$1; mkdir -p $O
printf '%02x\n' $(seq 0 255) | xargs -P 12 -I{} curl -sf --retry 3 -r 0-600000 -o $O/{}.json https://raw.githubusercontent.com/SingleStepTests/65816/main/v1/{}.n.json
