#include "core/Remarks.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/GameGlobals.h"

// ---- Remarks

static int RemarksToUpper(int c) {
    return c >= -128 && c < 256 ? toupper((unsigned char)c) : 0;
}

static void SetAllRemarkLevels(int level) {
    if (level < 0) {
        level = 0;
    } else if (level > REMARK_LEVEL_MAX) {
        level = REMARK_LEVEL_MAX;
    }
    // The level repeated in every group's two bits.
    g_remarkLevels = (__int64)level * 0x5555555555555555LL;
}

void OutputDebugStringF(const char* format, ...) {
    char buffer[1024];
    va_list args;
    va_start(args, format);
    _vsnprintf(buffer, sizeof(buffer) - 4, format, args);
    OutputDebugStringA(buffer);
}

void OutputRemarkStringF(const char* format, ...) {
    char buffer[1024];
    va_list args;
    va_start(args, format);
    _vsnprintf(buffer, sizeof(buffer) - 4, format, args);
    g_remarkWriter(buffer, RL_Always);
}

void OutputRemarkToDebugger(const char* text, int level) {
    OutputDebugStringA(text);
}

void (*g_remarkWriter)(const char* text, int level) = OutputRemarkToDebugger;

bool OutputMainRemarksF(int level, const char* format, ...) {
    if (!g_bOutputRemarks || (level != RL_Always && g_remarkLevels == 0)) {
        return false;
    }
    va_list args;
    va_start(args, format);
    return OutputRemarksVF(g_mainRemarkGroup, level, format, args);
}

void SetRemarkGroupLevel(unsigned int group, int level) {
    if (level < 0) {
        level = 0;
    } else if (level > REMARK_LEVEL_MAX) {
        level = REMARK_LEVEL_MAX;
    }
    int shift = group * 2;
    g_remarkLevels = (g_remarkLevels & ~((unsigned __int64)REMARK_LEVEL_MAX << shift))
        | ((unsigned __int64)level << shift);
}

bool RemarkGroupNameMatches(const char* groupName, const char* option) {
    while (*option != '\0') {
        if (RemarksToUpper(*option) != RemarksToUpper(*groupName)) {
            break;
        }
        ++option;
        ++groupName;
    }
    return *option == ' ' || *option == '\0';
}

// /R<level> sets every group's level, /R<level>:<group> the named group's (0 to 3).
void ParseRemarkOptions(const char* commandLine) {
    const char* p = commandLine;
    while (*p != '\0') {
        if (*p++ == '/' && *p == 'R') {
            unsigned int level = *++p - '0';
            if (level <= REMARK_LEVEL_MAX) {
                char separator = *++p;
                g_bOutputRemarks = 1;
                if (separator == ' ' || separator == '\0') {
                    SetAllRemarkLevels(level);
                } else {
                    ++p;
                    if (separator == ':') {
                        for (unsigned int group = 0; group < g_remarkGroupCount; ++group) {
                            if (RemarkGroupNameMatches(g_remarkGroups[group], p)) {
                                SetRemarkGroupLevel(group, level);
                            }
                        }
                    }
                }
            }
        }
    }
}

const char* RegisterRemarkGroup(const char* name) {
    unsigned int index = 0;
    while (index < g_remarkGroupCount && g_remarkGroups[index] != name) {
        ++index;
    }
    if (index < g_remarkGroupCount) {
        if (index != 0) {
            return NULL;
        }
    } else if (g_remarkGroupCount < REMARK_GROUP_CAPACITY) {
        g_remarkGroups[g_remarkGroupCount] = name;
        ++g_remarkGroupCount;
    } else {
        OutputMainRemarksF(RL_Always, "Remark Group List *** FULL ***");
    }
    g_remarkLevels = 0;
    ParseRemarkOptions(GetCommandLineA());
    OutputMainRemarksF(RL_Info, "Adding remark group #%d - \"%s\"", index, name);
    return name;
}

bool OutputRemarksVF(const char* group, int level, const char* format, va_list args) {
    unsigned int index = 0;
    while (index < g_remarkGroupCount && g_remarkGroups[index] != group) {
        ++index;
    }
    if (index >= g_remarkGroupCount) {
        OutputRemarkStringF("Remark Group \"%s\" *** NOT FOUND ***\n", group);
        index = 0;
    }
    if (level > (int)((g_remarkLevels >> (index * 2)) & REMARK_LEVEL_MAX)) {
        return false;
    }
    if (format != NULL) {
        char buffer[1024];
        strncpy(buffer, group, 64);
        char* text = buffer + strlen(buffer);
        *text++ = ':';
        *text++ = ' ';
        int length = _vsnprintf(text, buffer + sizeof(buffer) - 4 - text, format, args);
        text[length] = '\n';
        text[length + 1] = '\0';
        g_remarkWriter(buffer, level);
    }
    return true;
}

bool OutputIniParserRemarksF(int level, const char* format, ...) {
    if (!g_bOutputRemarks || (level != RL_Always && g_remarkLevels == 0)) {
        return false;
    }
    va_list args;
    va_start(args, format);
    return OutputRemarksVF(g_iniParserRemarkGroup, level, format, args);
}
