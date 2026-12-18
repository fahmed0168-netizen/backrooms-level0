#!/usr/bin/env python3
"""Turn a binary asset into a C++ byte array so builds stay self-contained."""
import sys

src, out, symbol = sys.argv[1], sys.argv[2], sys.argv[3]
data = open(src, 'rb').read()
with open(out, 'w') as f:
    f.write('// Generated from %s - do not edit.\n' % src)
    f.write('#include <cstddef>\n')
    f.write('extern const unsigned char %s[];\n' % symbol)
    f.write('extern const unsigned int %sSize;\n' % symbol)
    f.write('const unsigned char %s[] = {\n' % symbol)
    for i in range(0, len(data), 20):
        f.write(','.join(str(b) for b in data[i:i+20]) + ',\n')
    f.write('};\n')
    f.write('const unsigned int %sSize = %d;\n' % (symbol, len(data)))
print('embedded %s -> %s (%d bytes)' % (src, out, len(data)))
