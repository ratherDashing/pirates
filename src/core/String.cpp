#include "core/String.h"

#include <ctype.h>
#include <locale.h>
#include <malloc.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Never written: an empty string's length stays 0 and its characters stay a terminator.
EmptyStringBlock g_emptyStringBlock = {};

// Format flags of the length estimate, as the CRT's printf family reads them: 'h', 'l' and "I64" before the type.
enum {
    FORMAT_NARROW = 0x10000,
    FORMAT_WIDE = 0x20000,
    FORMAT_INT64 = 0x40000
};

// The classification functions take only EOF and unsigned char values.
static bool StringIsSpace(int c) {
    return c >= -128 && c < 256 && isspace((unsigned char)c) != 0;
}

static bool StringIsDigit(int c) {
    return c >= -128 && c < 256 && isdigit((unsigned char)c) != 0;
}

static bool StringIsPunct(int c) {
    return c >= -128 && c < 256 && ispunct((unsigned char)c) != 0;
}

static size_t StringTextLength(const char* text) {
    return strlen(text);
}

static size_t StringTextLength(const wchar_t* text) {
    return wcslen(text);
}

static int StringTextCompare(const char* a, const char* b) {
    return strcmp(a, b);
}

static int StringTextCompare(const wchar_t* a, const wchar_t* b) {
    return wcscmp(a, b);
}

template <>
String& String::InitFormat(const char* format, ...) {
    va_list args;
    va_start(args, format);
    m_chars = String::EmptyChars();
    FormatV(format, args);
    va_end(args);
    return *this;
}

template <>
String& String::AssignWide(const wchar_t* src) {
    if (src != NULL) {
        AssignWide(src, 0, (int)wcslen(src));
        return *this;
    }
    AssignWide(src, 0, 0);
    return *this;
}

template <class T>
BasicString<T> BasicString<T>::Mid(int first, int count) const {
    if (first < 0) {
        first = 0;
    }
    if (count < 0) {
        count = 0;
    }
    int length = Length();
    if (first + count > length) {
        count = length - first;
    }
    if (first > length) {
        count = 0;
    }
    if (first == 0 && count == length) {
        return *this;
    }
    BasicString part;
    part.AssignSub(m_chars, first, count);
    return part;
}

// The text from *pos up to the next separator; *pos moves past it, or to -1 at the last piece.
template <>
String String::Tokenize(int* pos, char separator) const {
    int start = *pos;
    int found = Find(separator, start);
    *pos = found;
    if (found >= 0) {
        *pos = found + 1;
        return Mid(start, found - start);
    }
    return Mid(start, Length() - start);
}

// The text between the next `open` from *pos and the `close` after it; *pos moves past the close, or to -1.
template <>
String String::Between(int* pos, char open, char close) const {
    String result;
    int first = Find(open, *pos);
    *pos = first;
    if (first >= 0) {
        first++;
        int last = Find(close, first);
        *pos = last;
        if (last >= 0) {
            *pos = last + 1;
            result = Mid(first, last - first);
        }
    }
    return result;
}

// The extension with its dot, empty when the last dot is not in the file name.
template <>
String String::Extension() const {
    String extension;
    int dot = ReverseFind('.');
    if (dot != -1 && ReverseFind('\\') < dot) {
        extension = Mid(dot, Length() - dot);
    }
    return extension;
}

template <>
void String::TrimEnd() {
    if (Length() != 0) {
        char* cut = NULL;
        for (char* p = m_chars + Length() - 1; p >= m_chars; p--) {
            if (!StringIsSpace(*p)) {
                break;
            }
            cut = p;
        }
        if (cut != NULL) {
            *cut = '\0';
            Header()->length = (int)(cut - m_chars);
        }
    }
}

template <>
void String::TrimEnd(char c) {
    char* chars = m_chars;
    if (Length() != 0) {
        char* cut = NULL;
        for (char* p = chars + Length() - 1; p >= chars; p--) {
            if (*p != c) {
                break;
            }
            cut = p;
        }
        if (cut != NULL) {
            *cut = '\0';
            Header()->length = (int)(cut - m_chars);
        }
    }
}

template <>
void String::TrimEnd(const char* set) {
    char* chars = m_chars;
    if (Length() != 0 && set != NULL && (int)strlen(set) > 0) {
        char* cut = NULL;
        for (char* p = chars + Length() - 1; p >= m_chars; p--) {
            if (strchr(set, *p) == NULL) {
                break;
            }
            cut = p;
        }
        if (cut != NULL) {
            *cut = '\0';
            Header()->length = (int)(cut - m_chars);
        }
    }
}

template <>
void String::TrimStart() {
    char* p = m_chars;
    if (Length() != 0) {
        while (StringIsSpace(*p)) {
            p++;
        }
        if (p != m_chars) {
            Header()->length += (int)(m_chars - p);
            memmove(m_chars, p, Length() + 1);
        }
    }
}

template <>
void String::TrimStart(char c) {
    char* chars = m_chars;
    if (Length() != 0) {
        char* p = chars;
        while (*p == c) {
            p++;
        }
        if (p != chars) {
            Header()->length += (int)(chars - p);
            memmove(m_chars, p, Length() + 1);
        }
    }
}

template <>
__declspec(noinline) void String::Trim(char c) {
    TrimStart(c);
    TrimEnd(c);
}

template <>
void String::TrimStart(const char* set) {
    char* p = m_chars;
    if (Length() != 0 && set != NULL && (int)strlen(set) > 0) {
        while (*p != '\0' && strchr(set, *p) != NULL) {
            p++;
        }
        if (p != m_chars) {
            Header()->length += (int)(m_chars - p);
            memmove(m_chars, p, Length() + 1);
        }
    }
}

template <class T>
int BasicString<T>::Delete(int index, int count) {
    if (index < 0) {
        index = 0;
    }
    int length = Length();
    if (count > length - index) {
        count = length - index;
    }
    if (index == 0 && count == length) {
        if (length != 0) {
            m_chars[0] = 0;
            Header()->length = 0;
        }
    } else if (count > 0 && index < length) {
        memmove(m_chars + index, m_chars + index + count, (length - index - count + 1) * sizeof(T));
        Header()->length -= count;
    }
    return Length();
}

template <>
int String::EraseAll(const char* text) {
    if (text != NULL && *text != '\0') {
        for (int pos = Find(text); pos != -1; pos = Find(text)) {
            Delete(pos, (int)strlen(text));
        }
    }
    return Length();
}

template <>
int String::Insert(int index, char c) {
    if (index < 0) {
        index = 0;
    } else if (index > Length()) {
        index = Length();
    }
    SetLength(Length() + 1);
    memmove(m_chars + index + 1, m_chars + index, Length() - index);
    m_chars[index] = c;
    return Length();
}

template <>
int String::Insert(int index, const char* text) {
    if (index < 0) {
        index = 0;
    } else if (index > Length()) {
        index = Length();
    }
    if (text != NULL) {
        int count = (int)strlen(text);
        if (count > 0) {
            SetLength(Length() + count);
            memmove(m_chars + index + count, m_chars + index, Length() - count - index + 1);
            memmove(m_chars + index, text, count);
        }
        return Length();
    }
    return Length();
}

// Shortens every run of c to one c; returns how many characters went.
template <>
int String::CollapseRuns(char c) {
    int oldLength = Length();
    int pos = ReverseFind(c);
    while (pos >= 0) {
        int before = pos - 1;
        while (before >= 0 && m_chars[before] == c) {
            before--;
        }
        Delete(before + 1, pos - before - 1);
        if (before <= 0) {
            break;
        }
#ifdef PIRATES_BUGFIX
        // ReverseFind looks before its limit only: before - 1 skips a run that ends just before the character kept.
        pos = ReverseFind(c, before);
#else
        pos = ReverseFind(c, before - 1);
#endif
    }
    return oldLength - Length();
}

template <>
int String::Replace(char from, char to) {
    int count = 0;
    if (from != to) {
        char* end = m_chars + Length();
        for (char* p = m_chars; p < end; p++) {
            if (*p == from) {
                *p = to;
                count++;
            }
        }
    }
    return count;
}

// Replaces every `from` with `to`; returns how many.
template <>
int String::Replace(const char* from, const char* to) {
    int count = 0;
    int fromLength = from != NULL ? (int)strlen(from) : 0;
    int toLength = to != NULL ? (int)strlen(to) : 0;
    if (fromLength <= 0) {
        return 0;
    }
    char* start = m_chars;
    char* end = start + Length();
    while (start < end) {
        char* target;
        while ((target = strstr(start, from)) != NULL) {
            count++;
            start = target + fromLength;
        }
        start += strlen(start) + 1;
    }
    if (count > 0) {
        int oldLength = Length();
        SetLength(oldLength + (toLength - fromLength) * count);
        start = m_chars;
        end = start + oldLength;
        while (start < end) {
            char* target;
            while ((target = strstr(start, from)) != NULL) {
                int balance = oldLength - (int)(target - m_chars + fromLength);
                memmove(target + toLength, target + fromLength, balance);
                memmove(target, to, toLength);
                start = target + toLength;
                start[balance] = '\0';
                oldLength += toLength - fromLength;
            }
            start += strlen(start) + 1;
        }
    }
    return count;
}

// Breaks the text into lines of at most `width` characters at spaces; returns the number of lines. A space
// before a punctuation mark that ends a word is not a break unless no other space fits.
template <>
int String::WordWrap(int width) {
    char* end = m_chars + Length();
    for (char* p = m_chars; p < end; p++) {
        if (*p == '\t') {
            *p = ' ';
        }
    }
    Trim(' ');
    CollapseRuns(' ');
    if (width > 0) {
        int lineStart = 0;
        while (lineStart < Length()) {
            int newline = Find('\n', lineStart);
            if (newline >= 0 && newline < lineStart + width) {
                lineStart = newline + 1;
                continue;
            }
            int limit = lineStart + width;
            int pos = limit;
            if (pos >= Length()) {
                pos = Length() - 1;
            }
            if (pos < limit) {
                lineStart = pos + 1;
                continue;
            }
            bool firstTry = true;
            int brk;
            do {
                brk = ReverseFind(' ', pos);
                if (brk >= 0) {
                    if (brk > lineStart) {
                        char next = brk + 1 < Length() ? m_chars[brk + 1] : '\0';
                        char afterNext = brk + 2 < Length() ? m_chars[brk + 2] : '\0';
                        if (!StringIsPunct(next) || (afterNext != '\0' && !StringIsSpace(afterNext))) {
                            m_chars[brk] = '\n';
                            continue;
                        }
                        if (firstTry) {
                            firstTry = false;
                            pos--;
                            continue;
                        }
                        firstTry = true;
                        pos++;
                    } else if (!firstTry) {
                        firstTry = true;
                        pos++;
                    }
                }
                brk = FindOneOf(" \n", pos + 1);
                pos = brk;
                if (brk < 0) {
                    break;
                }
            } while (m_chars[brk] != '\n');
            if (brk < 0) {
                lineStart = Length();
            } else {
                lineStart = brk + 1;
            }
        }
    }
    if (Length() == 0) {
        return 0;
    }
    return Count('\n', 0) + 1;
}

template <>
int String::Count(char c, int start) const {
    int count = 0;
    for (;;) {
        int found = Find(c, start);
        if (found < 0) {
            break;
        }
        count++;
        start = found + 1;
        if (start < 0) {
            break;
        }
    }
    return count;
}

// The next `word` from `start` that is not part of a longer word (no letter or digit on either side).
template <>
int String::FindWord(const char* word, int start) const {
    int wordLength = word != NULL ? (int)strlen(word) : 0;
    for (;;) {
        int pos = Find(word, start);
        if (pos < 0) {
            return pos;
        }
        char after = pos + wordLength < Length() ? m_chars[pos + wordLength] : '\0';
        char before = pos - 1 >= 0 ? m_chars[pos - 1] : '\0';
        if (!IsAlnumChar(before) && !IsAlnumChar(after)) {
            return pos;
        }
        start = pos + 1;
    }
}

template <>
void String::Format(const char* format, ...) {
    va_list args;
    va_start(args, format);
    FormatV(format, args);
    va_end(args);
}

// Sizes the buffer from an upper bound of the formatted length, then prints into it.
template <>
void String::FormatV(const char* format, va_list args) {
    va_list argsSave;
    va_copy(argsSave, args);
    int maxLength = 0;
    for (const char* p = format; *p != '\0'; p++) {
        if (*p != '%' || *++p == '%') {
            maxLength++;
            continue;
        }
        int itemLength = 0;
        int width = 0;
        for (; *p != '\0'; p++) {
            if (*p == '#') {
                maxLength += 2;
            } else if (*p == '*') {
                width = va_arg(args, int);
            } else if (*p != '-' && *p != '+' && *p != '0' && *p != ' ') {
                break;
            }
        }
        if (width == 0) {
            width = atoi(p);
            for (; *p != '\0' && StringIsDigit(*p); p++) {
            }
        }
        int precision = 0;
        if (*p == '.') {
            p++;
            if (*p == '*') {
                precision = va_arg(args, int);
                p++;
            } else {
                precision = atoi(p);
                for (; *p != '\0' && StringIsDigit(*p); p++) {
                }
            }
        }
        int modifier = 0;
        if (strncmp(p, "I64", 3) == 0) {
            p += 3;
            modifier = FORMAT_INT64;
        } else {
            switch (*p) {
            case 'h':
                modifier = FORMAT_NARROW;
                p++;
                break;
            case 'l':
                modifier = FORMAT_WIDE;
                p++;
                break;
            case 'F':
            case 'N':
            case 'L':
                p++;
                break;
            }
        }
        switch (*p | modifier) {
        case 'c':
        case 'C':
        case 'c' | FORMAT_NARROW:
        case 'C' | FORMAT_NARROW:
        case 'c' | FORMAT_WIDE:
        case 'C' | FORMAT_WIDE:
            itemLength = 1;
            va_arg(args, int);
            break;
        case 's':
        case 's' | FORMAT_NARROW:
        case 'S' | FORMAT_NARROW: {
            const char* text = va_arg(args, const char*);
            if (text == NULL) {
                itemLength = 6;
            } else {
                itemLength = (int)strlen(text);
                if (itemLength < 1) {
                    itemLength = 1;
                }
            }
            break;
        }
        case 'S':
        case 's' | FORMAT_WIDE:
        case 'S' | FORMAT_WIDE: {
            const wchar_t* text = va_arg(args, const wchar_t*);
            if (text == NULL) {
                itemLength = 6;
            } else {
                itemLength = (int)wcslen(text);
                if (itemLength < 1) {
                    itemLength = 1;
                }
            }
            break;
        }
        }
        if (itemLength != 0) {
            if (precision != 0 && itemLength >= precision) {
                itemLength = precision;
            }
            if (itemLength < width) {
                itemLength = width;
            }
        } else {
            switch (*p) {
            case 'd':
            case 'i':
            case 'u':
            case 'x':
            case 'X':
            case 'o':
                if (modifier & FORMAT_INT64) {
                    va_arg(args, __int64);
                } else {
                    va_arg(args, int);
                }
                itemLength = 32;
                if (itemLength < width + precision) {
                    itemLength = width + precision;
                }
                break;
            case 'e':
            case 'E':
            case 'g':
            case 'G':
                va_arg(args, double);
                itemLength = 128;
                if (itemLength < width + precision) {
                    itemLength = width + precision;
                }
                break;
            case 'f': {
                // 312 is the longest fixed-point double: a sign, 309 digits, the point and one more digit.
                char* temp = (char*)_alloca(width > 312 + precision + 6 ? width : 312 + precision + 6);
                double value = va_arg(args, double);
                sprintf(temp, "%*.*f", width, precision + 6, value);
                itemLength = (int)strlen(temp);
                break;
            }
            case 'p':
                va_arg(args, void*);
                itemLength = 32;
                if (itemLength < width + precision) {
                    itemLength = width + precision;
                }
                break;
            case 'n':
                va_arg(args, int*);
                break;
            }
        }
        maxLength += itemLength;
    }
    GetBuffer(maxLength);
    vsprintf(m_chars, format, argsSave);
    ReleaseBuffer();
}

// Replaces C escape sequences (\n, \", \x41, \101 ...) by the characters they stand for; a backslash before any
// other character stays.
template <>
void String::Unescape() {
    String digits;
    String out;
    int start = 0;
    int pos = Find('\\');
    while (pos != -1) {
        out += Mid(start, pos - start);
        start = pos + 1;
        if (start < Length()) {
            digits.Clear();
            char c;
            bool hex;
            switch (m_chars[start]) {
            case '"':
                c = '"';
                break;
            case '\'':
                c = '\'';
                break;
            case '?':
                c = '?';
                break;
            case '\\':
                c = '\\';
                break;
            case 'a':
                c = '\a';
                break;
            case 'b':
                c = '\b';
                break;
            case 'f':
                c = '\f';
                break;
            case 'n':
                c = '\n';
                break;
            case 'r':
                c = '\r';
                break;
            case 't':
                c = '\t';
                break;
            case 'v':
                c = '\v';
                break;
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
                hex = false;
                for (; start < Length(); start++) {
                    c = m_chars[start];
                    if (c < '0' || c > '7') {
                        break;
                    }
                    digits.AppendChar(c);
                }
                goto escapeRead;
            case 'x':
                hex = true;
                for (start++; start < Length(); start++) {
                    c = m_chars[start];
                    if ((c < '0' || c > '9') && (c < 'A' || c > 'F') && (c < 'a' || c > 'f')) {
                        break;
                    }
                    digits.AppendChar(c);
                }
                goto escapeRead;
            default:
                out.AppendChar('\\');
                out.AppendChar(m_chars[start]);
                goto escapeRead;
            }
            out.Append(&c, 1);
        escapeRead:
            if (digits.Length() == 0) {
                start++;
            } else {
                out.AppendChar((char)digits.ParseInt(hex ? 16 : 8));
            }
        }
        pos = Find('\\', start);
    }
    out += Mid(start, Length() - start);
    Assign(out.m_chars, out.Length());
}

template <class T>
__declspec(noinline) void BasicString<T>::AssignSub(const T* src, int start, int count) {
    if (count >= 0 && start >= 0 && src != NULL && src != m_chars) {
        if (count != 0) {
            SetLength(count);
            memmove(m_chars, src + start, count * sizeof(T));
            m_chars[Length()] = 0;
        } else {
            ClearOutOfLine();
        }
    }
}

template <>
void String::AssignWide(const wchar_t* src, int start, int count) {
    if (count >= 0 && start >= 0 && src != NULL) {
        WideString wide(src + start, count);
        String narrow;
        narrow.Format("%S", wide.m_chars);
        AssignSub(narrow.m_chars, 0, narrow.Length());
    }
}

// The number written in the string in the given radix (2 to 36), with an optional sign; any other character
// counts as a digit of the value its upper case has.
template <>
int String::ParseInt(int radix) const {
    int value = 0;
    if (radix < 2 || radix > 36) {
        return 0;
    }
    int place = 1;
    for (const char* p = m_chars + Length() - 1; p >= m_chars; p--) {
        if (p == m_chars && *p == '-') {
            value = -value;
        } else if (p != m_chars || *p != '+') {
            int c = *p;
            int digit;
            if (StringIsDigit(c)) {
                digit = *p - '0';
            } else {
                c = *p;
                digit = (c >= -128 && c < 256 ? toupper((unsigned char)c) : 0) - ('A' - 10);
            }
            value += digit * place;
        }
        place *= radix;
    }
    return value;
}

// A reversible scramble of the characters (each moves one up, wrapping past 0).
template <>
void String::Encrypt() {
    for (int i = 0; i < Length(); i++) {
#ifdef PIRATES_BUGFIX
        // char is signed: compared with 0xff the test never held, so 0xff became 0 and ended the text.
        if ((unsigned char)m_chars[i] == 0xff) {
#else
        if (m_chars[i] == 0xff) {
#endif
            m_chars[i] = 1;
        } else {
            m_chars[i]++;
        }
    }
}

template <>
void String::Decrypt() {
    for (int i = 0; i < Length(); i++) {
        if (m_chars[i] == 1) {
            m_chars[i] = (char)0xff;
        } else {
            m_chars[i]--;
        }
    }
}

template <class T>
__declspec(noinline) void BasicString<T>::Reallocate(int capacity) {
    if (capacity > 0) {
        string* old = Header();
        if (capacity != old->capacity) {
            char* block = new char[(capacity + 1) * sizeof(T) + sizeof(string)];
            m_chars = reinterpret_cast<T*>(block + sizeof(string));
            reinterpret_cast<string*>(block)->capacity = capacity;
            Header()->length = old->length;
            if (old->length > 0) {
                memcpy(m_chars, old + 1, (old->length + 1) * sizeof(T));
            } else {
                m_chars[0] = 0;
            }
            if (old != &g_emptyStringBlock.header) {
                delete[] reinterpret_cast<char*>(old);
            }
        }
    }
}

template <class T>
void BasicString<T>::SetLength(int length) {
    SetLengthInline(length);
}

template <>
WideString& WideString::AssignNarrow(const char* src) {
    if (src != NULL) {
        AssignNarrow(src, 0, (int)strlen(src));
        return *this;
    }
    AssignNarrow(src, 0, 0);
    return *this;
}

template <>
void WideString::TrimEnd(const wchar_t* set) {
    if (Length() != 0 && set != NULL && (int)wcslen(set) > 0) {
        wchar_t* cut = NULL;
        for (wchar_t* p = m_chars + Length() - 1; p >= m_chars; p--) {
            if (wcschr(set, *p) == NULL) {
                break;
            }
            cut = p;
        }
        if (cut != NULL) {
            *cut = L'\0';
            Header()->length = (int)(cut - m_chars);
        }
    }
}

template <>
void WideString::TrimStart(const wchar_t* set) {
    if (Length() != 0 && set != NULL && (int)wcslen(set) > 0) {
        wchar_t* p = m_chars;
        while (*p != L'\0' && wcschr(set, *p) != NULL) {
            p++;
        }
        if (p != m_chars) {
            Header()->length -= (int)(p - m_chars);
            memmove(m_chars, p, (Length() + 1) * sizeof(wchar_t));
        }
    }
}

template <>
void WideString::Format(const wchar_t* format, ...) {
    va_list args;
    va_start(args, format);
    FormatV(format, args);
    va_end(args);
}

// As String::FormatV. Narrow characters and strings in the arguments are converted in the "C" locale.
template <>
void WideString::FormatV(const wchar_t* format, va_list args) {
    va_list argsSave;
    va_copy(argsSave, args);
    bool narrowArgs = false;
    int maxLength = 0;
    for (const wchar_t* p = format; *p != L'\0'; p++) {
        if (*p != L'%' || *++p == L'%') {
            maxLength++;
            continue;
        }
        int itemLength = 0;
        int width = 0;
        for (; *p != L'\0'; p++) {
            if (*p == L'#') {
                maxLength += 2;
            } else if (*p == L'*') {
                width = va_arg(args, int);
            } else if (*p != L'-' && *p != L'+' && *p != L'0' && *p != L' ') {
                break;
            }
        }
        if (width == 0) {
            width = _wtoi(p);
            for (; *p != L'\0' && iswdigit(*p); p++) {
            }
        }
        int precision = 0;
        if (*p == L'.') {
            p++;
            if (*p == L'*') {
                precision = va_arg(args, int);
                p++;
            } else {
                precision = _wtoi(p);
                for (; *p != L'\0' && iswdigit(*p); p++) {
                }
            }
        }
        int modifier = 0;
        if (wcsncmp(p, L"I64", 3) == 0) {
            p += 3;
            modifier = FORMAT_INT64;
        } else {
            switch (*p) {
            case L'h':
                modifier = FORMAT_NARROW;
                p++;
                break;
            case L'l':
                modifier = FORMAT_WIDE;
                p++;
                break;
            case L'F':
            case L'N':
            case L'L':
                p++;
                break;
            }
        }
        switch (*p | modifier) {
        case 'C':
        case 'c' | FORMAT_NARROW:
        case 'C' | FORMAT_NARROW:
            itemLength = 1;
            va_arg(args, int);
            narrowArgs = true;
            break;
        case 'c':
        case 'c' | FORMAT_WIDE:
        case 'C' | FORMAT_WIDE:
            itemLength = 1;
            va_arg(args, int);
            break;
        case 'S':
        case 's' | FORMAT_NARROW:
        case 'S' | FORMAT_NARROW: {
            const char* text = va_arg(args, const char*);
            if (text == NULL) {
                itemLength = 6;
            } else {
                itemLength = (int)strlen(text);
                if (itemLength < 1) {
                    itemLength = 1;
                }
            }
            narrowArgs = true;
            break;
        }
        case 's':
        case 's' | FORMAT_WIDE:
        case 'S' | FORMAT_WIDE: {
            const wchar_t* text = va_arg(args, const wchar_t*);
            if (text == NULL) {
                itemLength = 6;
            } else {
                itemLength = (int)wcslen(text);
                if (itemLength < 1) {
                    itemLength = 1;
                }
            }
            break;
        }
        }
        if (itemLength != 0) {
            if (precision != 0 && itemLength >= precision) {
                itemLength = precision;
            }
            if (itemLength < width) {
                itemLength = width;
            }
        } else {
            switch (*p) {
            case L'd':
            case L'i':
            case L'u':
            case L'x':
            case L'X':
            case L'o':
                if (modifier & FORMAT_INT64) {
                    va_arg(args, __int64);
                } else {
                    va_arg(args, int);
                }
                itemLength = 32;
                if (itemLength < width + precision) {
                    itemLength = width + precision;
                }
                break;
            case L'e':
            case L'E':
            case L'g':
            case L'G':
                va_arg(args, double);
                itemLength = 128;
                if (itemLength < width + precision) {
                    itemLength = width + precision;
                }
                break;
            case L'f': {
                wchar_t* temp = (wchar_t*)_alloca(width > 312 + precision + 6 ? width : 312 + precision + 6);
                double value = va_arg(args, double);
                swprintf(temp, L"%*.*f", width, precision + 6, value);
                itemLength = (int)wcslen(temp);
                break;
            }
            case L'p':
                va_arg(args, void*);
                itemLength = 32;
                if (itemLength < width + precision) {
                    itemLength = width + precision;
                }
                break;
            case L'n':
                va_arg(args, int*);
                break;
            }
        }
        maxLength += itemLength;
    }
    if (narrowArgs) {
        LocaleSwitch locale(LC_CTYPE, "C");
        GetBuffer(maxLength);
        vswprintf(m_chars, format, argsSave);
    } else {
        GetBuffer(maxLength);
        vswprintf(m_chars, format, argsSave);
    }
    ReleaseBuffer();
}

template <>
void WideString::AssignNarrow(const char* src, int start, int count) {
    if (count >= 0 && start >= 0 && src != NULL) {
        String narrow(src + start, count);
        WideString wide;
        wide.Format(L"%S", narrow.m_chars);
        AssignSub(wide.m_chars, 0, wide.Length());
    }
}

template <class T>
BasicString<T>::BasicString(const T* src, int count) : m_chars(EmptyChars()) {
    Assign(src, count);
}

template <>
String::BasicString(const char* src, int count) : m_chars(EmptyChars()) {
    SetLength(count);
    Assign(src, count);
}

template <>
String::BasicString(char c, int count) : m_chars(EmptyChars()) {
    SetLengthInline(count);
    if (count > 0) {
        // _strnset stops at a terminator: the block is filled with something else first.
        memset(m_chars, 1, count);
        _strnset(m_chars, c, count);
        m_chars[count] = '\0';
    }
}

LocaleSwitch::LocaleSwitch(int category, const char* locale) {
    const char* current = setlocale(category, NULL);
    if (current == NULL || *current == '\0') {
        m_saved = NULL;
    } else {
        m_saved = new char[strlen(current) + 1];
        if (m_saved != NULL) {
            strcpy(m_saved, current);
        }
    }
    m_category = category;
    setlocale(category, locale);
}

template <class T>
__declspec(noinline) BasicString<T>::BasicString(const T* text) : m_chars(EmptyChars()) {
    if (text != NULL) {
        Assign(text, (int)StringTextLength(text));
    }
}

template <class T>
BasicString<T>& BasicString<T>::operator+=(const T* text) {
    Append(text, text != NULL ? (int)StringTextLength(text) : 0);
    return *this;
}

template <class T>
BasicString<T>& BasicString<T>::operator+=(const BasicString& other) {
    Append(other.m_chars, other.Length());
    return *this;
}

template <class T>
bool BasicString<T>::operator==(const BasicString& other) const {
    return StringTextCompare(m_chars, other.m_chars) == 0;
}

template <class T>
bool BasicString<T>::operator!=(const BasicString& other) const {
    return StringTextCompare(m_chars, other.m_chars) != 0;
}

template <class T>
__declspec(noinline) void BasicString<T>::Free() {
    string* header = Header();
    if (header != NULL && header != &g_emptyStringBlock.header) {
        delete[] reinterpret_cast<char*>(header);
    }
    m_chars = EmptyChars();
}

template <class T>
BasicString<T> BasicString<T>::Left(int count) const {
    if (count < 0) {
        count = 0;
    }
    int length = Length();
    if (count > length) {
        count = length;
    }
    if (length < 0) {
        count = 0;
    }
    if (count == length) {
        return *this;
    }
    BasicString part;
    part.AssignSub(m_chars, 0, count);
    return part;
}

String operator+(const char* lhs, const String& rhs) {
    String joined;
    joined = lhs;
    joined.Append(rhs.m_chars, rhs.Length());
    return joined;
}

String operator+(const String& lhs, const char* rhs) {
    String joined;
    joined.Assign(lhs.m_chars, lhs.Length());
    joined.Append(rhs, rhs != NULL ? (int)strlen(rhs) : 0);
    return joined;
}

String operator+(const String& lhs, const String& rhs) {
    String joined;
    joined.Assign(lhs.m_chars, lhs.Length());
    joined.Append(rhs.m_chars, rhs.Length());
    return joined;
}

String operator+(const String& lhs, char rhs) {
    String joined;
    joined.Assign(lhs.m_chars, lhs.Length());
    joined.AppendChar(rhs);
    return joined;
}

String operator+(char lhs, const String& rhs) {
    String joined;
    joined.AssignChar(lhs);
    joined.Append(rhs.m_chars, rhs.Length());
    return joined;
}

template <>
String& String::AssignChar(char c) {
    Assign(&c, c != '\0');
    return *this;
}

template String::BasicString(const char* text);
template String& String::operator=(const char* text);
template String& String::operator+=(const char* text);
template String& String::operator+=(const String& other);
template void String::Free();
template bool String::operator==(const String& other) const;
template bool String::operator!=(const String& other) const;
template String String::Left(int count) const;
template String& String::AppendChar(char c);
template String::BasicString(const String& other);
template String& String::operator=(const String& other);
template void String::Reallocate(int capacity);
template void String::SetLength(int length);
template void String::Clear();
template void String::AssignSub(const char* src, int start, int count);
template char* String::GetBuffer(int minLength);
template void String::ReleaseBuffer(int length);
template int String::Delete(int index, int count);
template String String::Mid(int first, int count) const;

template WideString::BasicString(const WideString& other);
template WideString::BasicString(const wchar_t* src, int count);
template WideString& WideString::operator=(const WideString& other);
template void WideString::Reallocate(int capacity);
template void WideString::SetLength(int length);
template void WideString::Clear();
template void WideString::AssignSub(const wchar_t* src, int start, int count);
template wchar_t* WideString::GetBuffer(int minLength);
template void WideString::ReleaseBuffer(int length);
template WideString WideString::Mid(int first, int count) const;
template WideString& WideString::AppendChar(wchar_t c);
template WideString::BasicString(const wchar_t* text);
template WideString& WideString::operator=(const wchar_t* text);
template WideString& WideString::operator+=(const wchar_t* text);
template WideString& WideString::operator+=(const WideString& other);
template void WideString::Free();
