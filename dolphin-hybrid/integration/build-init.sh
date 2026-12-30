#!/bin/bash
set -eu
cd "$(dirname "$0")"
g++ -std=c++20 init.cpp -o init-db $(pkg-config --cflags --libs Qt6Core) -l:libKF6BalooEngine.so.6
