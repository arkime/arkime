import os
import sys

# A script that fails while it is loading, see tests/python.t
# Python prints the traceback to stderr, which is where the test reads the sessions from.
sys.stderr = open(os.devnull, "w")

raise RuntimeError("this script fails to load")
