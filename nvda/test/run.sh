#!/bin/sh
# Linux test of the NVDA driver against fake NVDA modules (fakenvda/);
# the engine is built as a .so named lib/x64/svtts.dll.
set -e
cd "$(dirname "$0")"
rm -rf build && mkdir -p build/softvoice/lib/x64
cp ../addon/synthDrivers/softvoice/__init__.py build/softvoice/
gcc -std=c89 -O2 -shared -fPIC -o build/softvoice/lib/x64/svtts.dll ../dll/svttsdll.c ../../src/sv_*.c
python3 test_driver.py
python3 stress.py
