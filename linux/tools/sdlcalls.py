"""One-off: rewrites the game's single-call uses of user32 (key state, cursor, window geometry, posted messages) as
`#ifdef PIRATES_LINUX` / `#else` pairs, the Linux side calling platform/SdlHost.h. Kept for the record of what was
mechanical; the structural sites (window creation, the message loops, monitors) were written by hand.

    python3 linux/tools/sdlcalls.py
"""
import os, re

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SKIP = ('src/platform/Application.cpp', 'src/platform/CrashHandler.cpp', 'src/platform/SdlHost.cpp',
        'src/platform/SdlHost.h', 'src/cpu_gate.cpp', 'src/platform/AccessibilityKeys.cpp',
        'src/platform/AccessibilityKeys.h', 'src/platform/SingleInstance.cpp')
ARG = r'[A-Za-z_][A-Za-z0-9_.>-]*'   # a simple first argument: the window
RULES = [
    (r'\bGetAsyncKeyState\(', 'SdlKeyState('),
    (r'\bGetKeyState\(', 'SdlKeyToggle('),
    (r'\bMapVirtualKeyA\(', 'SdlMapVirtualKey('),
    (r'\bVkKeyScanA\(', 'SdlVkKeyScan('),
    (r'\bSetCursor\(', 'SdlSetCursor('),
    (r'\bGetCursor\(\)', 'SdlGetCursor()'),
    (r'\bShowCursor\(', 'SdlShowCursor('),
    (r'\bLoadCursorA\(NULL, ', 'SdlLoadCursor('),
    (r'\bPostMessageA\(%s, ' % ARG, 'SdlPostMessage('),
    (r'\bGetClientRect\(%s, ' % ARG, 'SdlGetClientRect('),
    (r'\bClientToScreen\(%s, ' % ARG, 'SdlClientToScreen('),
    (r'\bScreenToClient\(%s, ' % ARG, 'SdlScreenToClient('),
    (r'\bIsIconic\(%s\)' % ARG, 'SdlIsMinimized()'),
    (r'\bIsZoomed\(%s\)' % ARG, 'SdlIsMaximized()'),
    (r'\bShowWindow\(%s, ' % ARG, 'SdlShowWindow('),
    (r'\bMessageBoxA\(%s, ' % ARG, 'SdlMessageBox('),
    (r'\bGetMessageTime\(\)', 'SdlMessageTime()'),
    (r'\bWaitMessage\(\)', 'SdlWaitMessage()'),
    (r'\bPostQuitMessage\(', 'SdlPostQuit('),
]
INCLUDE = ['#ifdef PIRATES_LINUX', '#include "platform/SdlHost.h"', '#endif']


def convert(line):
    out = line
    for pattern, replacement in RULES:
        out = re.sub(pattern, replacement, out)
    return out


def main():
    total = 0
    for dirpath, _, names in os.walk(os.path.join(ROOT, 'src')):
        for name in sorted(names):
            path = os.path.join(dirpath, name)
            rel = os.path.relpath(path, ROOT)
            if not name.endswith(('.cpp', '.h')) or rel in SKIP:
                continue
            text = open(path, newline='').read()
            if 'platform/SdlHost.h' in text:
                continue   # already done
            nl = '\r\n' if '\r\n' in text else '\n'
            lines = text.split(nl)
            out, i, changed = [], 0, 0
            while i < len(lines):
                if convert(lines[i]) == lines[i] or lines[i].lstrip().startswith('//'):
                    out.append(lines[i])
                    i += 1
                    continue
                j = i
                while j < len(lines) and convert(lines[j]) != lines[j]:
                    j += 1
                out.append('#ifdef PIRATES_LINUX')
                out.extend(convert(l) for l in lines[i:j])
                out.append('#else')
                out.extend(lines[i:j])
                out.append('#endif')
                changed += j - i
                i = j
            if not changed:
                continue
            # the include, after the last #include at the top level of the file
            depth, last = 0, -1
            for k, l in enumerate(out):
                s = l.strip()
                if s.startswith('#if'):
                    depth += 1
                elif s.startswith('#endif'):
                    depth -= 1
                elif s.startswith('#include') and depth <= (1 if name.endswith('.h') else 0):
                    last = k
                elif s and not s.startswith(('#', '//')) and last >= 0 and k > last + 40:
                    break
            out[last + 1:last + 1] = INCLUDE
            open(path, 'w', newline='').write(nl.join(out))
            print('%-40s %d lines' % (rel, changed))
            total += changed
    print('%d lines' % total)


main()
