#!/bin/bash
cd "$(dirname "$0")"; KB=${KB:-../../utils/kb_bench}
{
for t in status disconnect poll req call; do $KB deliver awgn -12 400 1012 $t; done
for t in accept status disconnect poll req call; do $KB deliver awgn -13 400 1013 $t; done
echo done
} > awgn.txt 2>&1
