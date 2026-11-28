import sys
import lief

src, lib, out = sys.argv[1], sys.argv[2], sys.argv[3]
binary = lief.parse(src)
if binary is None:
    sys.exit("LIEF could not parse " + src)
binary.add_library(lib)
binary.write(out)
print("wrote", out, "with extra dependency", lib)
