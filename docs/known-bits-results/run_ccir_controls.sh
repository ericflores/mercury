#!/bin/bash
cd "$(dirname "$0")"; KB=${KB:-../../utils/kb_bench}
{
for x in -18 -16; do
  for t in accept status disconnect poll req call; do $KB deliver ccir-poor $x 400 $((2000 + ${x#-})) $t; done
done
echo done
} > ccir.txt 2>&1
{
for t in status poll req; do $KB deliver awgn -12 300 3012 $t wrongseed; done
$KB noise 1000 4001
echo done
} > controls.txt 2>&1
