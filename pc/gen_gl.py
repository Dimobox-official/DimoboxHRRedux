# генерирует compat/GLES3/gl32.h и gl_funcs.inc: все функции GLES 3.2 через указатели (загрузка wglGetProcAddress)
import re, os, sys
here = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(here, 'compat/khronos/gl32_khr.h'), encoding='utf-8').read()
names = re.findall(r'GL_APICALL\s+[^;]*?GL_APIENTRY\s+(gl\w+)\s*\(', src)
pfn = set(re.findall(r'typedef[^;]*\(GL_APIENTRYP\s+(PFNGL\w+PROC)\)', src))
names = [n for n in dict.fromkeys(names) if 'PFN' + n.upper() + 'PROC' in pfn]
with open(os.path.join(here, 'compat/GLES3/gl32.h'), 'w', encoding='utf-8') as f:
    f.write('// PC: GLES 3.2 через указатели функций (gen_gl.py)\n#pragma once\n#define GL_GLES_PROTOTYPES 0\n#include "../khronos/gl32_khr.h"\n')
    for n in names: f.write('extern PFN%sPROC pc_%s;\n#define %s pc_%s\n' % (n.upper(), n, n, n))
    f.write('void pcLoadGL(void* (*get)(const char*));\n')
with open(os.path.join(here, 'gl_funcs.inc'), 'w') as f:
    for n in names: f.write('X(%s, PFN%sPROC)\n' % (n, n.upper()))
print(len(names))
