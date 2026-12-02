#!/bin/bash
# False-accept controls of docs/OSD-CHAIN-FINDINGS.md: other sessions' frames
# (wrongseed) and noise-only windows, through the chain.
cd "$(dirname "$0")"; KB=${KB:-../../utils/kb_bench}
{
for t in status poll req; do $KB chain awgn -12 300 3012 $t wrongseed; done
$KB chain awgn -13 300 3013 accept wrongseed
$KB chainnoise 2000 4001
echo done
} > controls.txt 2>&1
