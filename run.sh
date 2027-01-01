#!/bin/bash

clear
echo "compiling..."
if gcc -o memmon thirdparty/hashtable/hashtable.c main.c memmon.c; then
  echo "finished! running..."
  ./memmon.exe
else
  echo "failed!"
fi