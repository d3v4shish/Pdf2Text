//========================================================================
//
// pdftotext.cc
//
// Copyright 1997-2003 Glyph & Cog, LLC
//
// Modified for Debian by Hamish Moffatt, 22 May 2002.
//
//========================================================================

//========================================================================
//
// Modified under the Poppler project - http://poppler.freedesktop.org
//
// All changes made under the Poppler project to this file are licensed
// under GPL version 2 or later
//
// Copyright (C) 2006 Dominic Lachowicz <cinamod@hotmail.com>
// Copyright (C) 2007-2008, 2010, 2011, 2017-2022, 2024-2026 Albert Astals Cid <aacid@kde.org>
// Copyright (C) 2009 Jan Jockusch <jan@jockusch.de>
// Copyright (C) 2010, 2013 Hib Eris <hib@hiberis.nl>
// Copyright (C) 2010 Kenneth Berland <ken@hero.com>
// Copyright (C) 2011 Tom Gleason <tom@buildadam.com>
// Copyright (C) 2011 Steven Murdoch <Steven.Murdoch@cl.cam.ac.uk>
// Copyright (C) 2013 Yury G. Kudryashov <urkud.urkud@gmail.com>
// Copyright (C) 2013 Suzuki Toshiya <mpsuzuki@hiroshima-u.ac.jp>
// Copyright (C) 2015 Jeremy Echols <jechols@uoregon.edu>
// Copyright (C) 2017 Adrian Johnson <ajohnson@redneon.com>
// Copyright (C) 2018 Klarälvdalens Datakonsult AB, a KDAB Group company, <info@kdab.com>. Work sponsored by the LiMux project of the city of Munich
// Copyright (C) 2018 Adam Reichold <adam.reichold@t-online.de>
// Copyright (C) 2018 Sanchit Anand <sanxchit@gmail.com>
// Copyright (C) 2019 Dan Shea <dan.shea@logical-innovations.com>
// Copyright (C) 2019, 2021 Oliver Sander <oliver.sander@tu-dresden.de>
// Copyright (C) 2021 William Bader <williambader@hotmail.com>
// Copyright (C) 2022 kVdNi <kVdNi@waqa.eu>
// Copyright (C) 2025, 2026 g10 Code GmbH, Author: Sune Stolborg Vuorela <sune@vuorela.dk>
// Copyright (C) 2025 Hagen Möbius <hagen.moebius@googlemail.com>
// Copyright (C) 2026 Ojas Maheshwari <workonlyojas@gmail.com>
// Copyright (C) 2026 Aditya Tiwari <suntiwari3495@gmail.com>
//
// To see a description of the changes please see the Changelog file that
// came with your tarball or type make ChangeLog if you are building from git
//
//========================================================================

#include "config.h"
#include <poppler-config.h>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <cstring>
#include "parseargs.h"
#include "printencodings.h"
#include "goo/GooString.h"
#include "GlobalParams.h"
#include "Object.h"
#include "Dict.h"
#include "XRef.h"
#include "Catalog.h"
#include "Page.h"
#include "PDFDoc.h"
#include "PDFDocFactory.h"
#include "OutputDev.h"
#include "TextOutputDev.h"
#include "CharTypes.h"
#include "UnicodeMap.h"
#include "PDFDocEncoding.h"
#include "UTF.h"
#include "Error.h"
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#    include <immintrin.h>
#endif
#if defined(_WIN32) || defined(__CYGWIN__)
#    include <fcntl.h> // for O_BINARY
#    include <io.h> // for _setmode
#endif
#include "Win32Console.h"
#include "DateInfo.h"

static void printInfoString(FILE *f, Dict *infoDict, const char *key, const char *text1, const char *text2, const UnicodeMap *uMap);
static void printInfoDate(FILE *f, Dict *infoDict, const char *key, const char *text1, const char *text2);
void printDocBBox(FILE *f, PDFDoc *doc, TextOutputDev *textOut, int first, int last);
void printWordBBox(FILE *f, PDFDoc *doc, TextOutputDev *textOut, int first, int last);
void printTSVBBox(FILE *f, PDFDoc *doc, TextOutputDev *textOut, int first, int last);

enum class PageRenderMode
{
    Text,
    DocBBox,
    WordBBox,
    TSV,
};

static int firstPage = 1;
static int lastPage = 0;
static double resolution = 72.0;
static int x = 0;
static int y = 0;
static int w = 0;
static int h = 0;
static bool bbox = false;
static bool bboxLayout = false;
static bool physLayout = false;
static bool useCropBox = false;
static double colspacing = TextOutputDev::minColSpacing1_default;
static double fixedPitch = 0;
static bool rawOrder = false;
static bool unordered = false;
static bool discardDiag = false;
static bool htmlMeta = false;
static char textEncName[128] = "";
static char textEOLStr[16] = "";
static bool noPageBreaks = false;
static char ownerPassword[33] = "\001";
static char userPassword[33] = "\001";
static bool quiet = false;
static bool printVersion = false;
static bool printHelp = false;
static bool printEnc = false;
static bool tsvMode = false;
static int threadCount = 1;
static char hyphenModeStr[16] = "";

static const ArgDesc argDesc[] = { { .arg = "-f", .kind = argInt, .val = &firstPage, .size = 0, .usage = "first page to convert" },
                                   { .arg = "-l", .kind = argInt, .val = &lastPage, .size = 0, .usage = "last page to convert" },
                                   { .arg = "-r", .kind = argFP, .val = &resolution, .size = 0, .usage = "resolution, in DPI (default is 72)" },
                                   { .arg = "-x", .kind = argInt, .val = &x, .size = 0, .usage = "x-coordinate of the crop area top left corner" },
                                   { .arg = "-y", .kind = argInt, .val = &y, .size = 0, .usage = "y-coordinate of the crop area top left corner" },
                                   { .arg = "-W", .kind = argInt, .val = &w, .size = 0, .usage = "width of crop area in pixels (default is 0)" },
                                   { .arg = "-H", .kind = argInt, .val = &h, .size = 0, .usage = "height of crop area in pixels (default is 0)" },
                                   { .arg = "-layout", .kind = argFlag, .val = &physLayout, .size = 0, .usage = "maintain original physical layout" },
                                   { .arg = "-fixed", .kind = argFP, .val = &fixedPitch, .size = 0, .usage = "assume fixed-pitch (or tabular) text" },
                                   { .arg = "-raw", .kind = argFlag, .val = &rawOrder, .size = 0, .usage = "keep strings in content stream order" },
                                   { .arg = "-unordered", .kind = argFlag, .val = &unordered, .size = 0, .usage = "emit decoded text in arbitrary order without layout reconstruction" },
                                   { .arg = "-remove-hyphens", .kind = argString, .val = hyphenModeStr, .size = sizeof(hyphenModeStr), .usage = "end-of-line hyphen handling: none, soft, or all (default: all)" },
                                   { .arg = "-nodiag", .kind = argFlag, .val = &discardDiag, .size = 0, .usage = "discard diagonal text" },
                                   { .arg = "-htmlmeta", .kind = argFlag, .val = &htmlMeta, .size = 0, .usage = "generate a simple HTML file, including the meta information" },
                                   { .arg = "-tsv", .kind = argFlag, .val = &tsvMode, .size = 0, .usage = "generate a simple TSV file, including the meta information for bounding boxes" },
                                   { .arg = "-threads", .kind = argInt, .val = &threadCount, .size = 0, .usage = "number of worker threads for page extraction (default is 1, 0 uses hardware concurrency)" },
                                   { .arg = "-enc", .kind = argString, .val = textEncName, .size = sizeof(textEncName), .usage = "output text encoding name" },
                                   { .arg = "-listenc", .kind = argFlag, .val = &printEnc, .size = 0, .usage = "list available encodings" },
                                   { .arg = "-eol", .kind = argString, .val = textEOLStr, .size = sizeof(textEOLStr), .usage = "output end-of-line convention (unix, dos, or mac)" },
                                   { .arg = "-nopgbrk", .kind = argFlag, .val = &noPageBreaks, .size = 0, .usage = "don't insert page breaks between pages" },
                                   { .arg = "-bbox", .kind = argFlag, .val = &bbox, .size = 0, .usage = "output bounding box for each word and page size to html. Sets -htmlmeta" },
                                   { .arg = "-bbox-layout", .kind = argFlag, .val = &bboxLayout, .size = 0, .usage = "like -bbox but with extra layout bounding box data.  Sets -htmlmeta" },
                                   { .arg = "-cropbox", .kind = argFlag, .val = &useCropBox, .size = 0, .usage = "use the crop box rather than media box" },
                                   { .arg = "-colspacing",
                                     .kind = argFP,
                                     .val = &colspacing,
                                     .size = 0,
                                     .usage = "how much spacing we allow after a word before considering adjacent text to be a new column, as a fraction of the font size (default is 0.7, old releases had a 0.3 default)" },
                                   { .arg = "-opw", .kind = argString, .val = ownerPassword, .size = sizeof(ownerPassword), .usage = "owner password (for encrypted files)" },
                                   { .arg = "-upw", .kind = argString, .val = userPassword, .size = sizeof(userPassword), .usage = "user password (for encrypted files)" },
                                   { .arg = "-q", .kind = argFlag, .val = &quiet, .size = 0, .usage = "don't print any messages or errors" },
                                   { .arg = "-v", .kind = argFlag, .val = &printVersion, .size = 0, .usage = "print copyright and version info" },
                                   { .arg = "-h", .kind = argFlag, .val = &printHelp, .size = 0, .usage = "print usage information" },
                                   { .arg = "-help", .kind = argFlag, .val = &printHelp, .size = 0, .usage = "print usage information" },
                                   { .arg = "--help", .kind = argFlag, .val = &printHelp, .size = 0, .usage = "print usage information" },
                                   { .arg = "-?", .kind = argFlag, .val = &printHelp, .size = 0, .usage = "print usage information" },
                                   {} };

static bool hasXmlSpecialScalar(const char *s, size_t len)
{
    for (size_t i = 0; i < len; ++i) {
        switch (s[i]) {
        case '&':
        case '\'':
        case '"':
        case '<':
        case '>':
            return true;
        default:
            break;
        }
    }
    return false;
}

#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
__attribute__((target("avx2"))) static bool hasXmlSpecialAvx2(const char *s, size_t len)
{
    const __m256i amp = _mm256_set1_epi8('&');
    const __m256i apos = _mm256_set1_epi8('\'');
    const __m256i quot = _mm256_set1_epi8('"');
    const __m256i lt = _mm256_set1_epi8('<');
    const __m256i gt = _mm256_set1_epi8('>');
    size_t i = 0;
    for (; i + 32 <= len; i += 32) {
        const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(s + i));
        __m256i match = _mm256_or_si256(_mm256_cmpeq_epi8(v, amp), _mm256_cmpeq_epi8(v, apos));
        match = _mm256_or_si256(match, _mm256_cmpeq_epi8(v, quot));
        match = _mm256_or_si256(match, _mm256_cmpeq_epi8(v, lt));
        match = _mm256_or_si256(match, _mm256_cmpeq_epi8(v, gt));
        if (_mm256_movemask_epi8(match)) {
            return true;
        }
    }
    return hasXmlSpecialScalar(s + i, len - i);
}
#endif

static bool hasXmlSpecial(const char *s, size_t len)
{
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    if (__builtin_cpu_supports("avx2")) {
        return hasXmlSpecialAvx2(s, len);
    }
#endif
    return hasXmlSpecialScalar(s, len);
}

static void appendXmlTokenReplace(std::string &result, const char *inString, size_t len)
{
    if (!hasXmlSpecial(inString, len)) {
        result.append(inString, len);
        return;
    }

    const char *end = inString + len;
    for (const char *p = inString; p != end; ++p) {
        switch (*p) {
        case '&':
            result.append("&amp;");
            break;
        case '\'':
            result.append("&apos;");
            break;
        case '"':
            result.append("&quot;");
            break;
        case '<':
            result.append("&lt;");
            break;
        case '>':
            result.append("&gt;");
            break;
        default:
            result.push_back(*p);
            break;
        }
    }
}

static std::string myXmlTokenReplace(const char *inString)
{
    const size_t len = strlen(inString);
    if (!hasXmlSpecial(inString, len)) {
        return std::string(inString, len);
    }

    std::string result;
    result.reserve(len);
    appendXmlTokenReplace(result, inString, len);
    return result;
}

static void appendWordText(std::string &out, const TextWord *word, const UnicodeMap *uMap, bool utf8Map)
{
    if (utf8Map) {
        bool ascii = true;
        for (int i = 0; i < word->getLength(); ++i) {
            if (*word->getChar(i) >= 0x80) {
                ascii = false;
                break;
            }
        }
        if (ascii) {
            out.reserve(out.size() + word->getLength());
            for (int i = 0; i < word->getLength(); ++i) {
                out.push_back(static_cast<char>(*word->getChar(i)));
            }
            return;
        }
    }

    char buf[8];
    for (int i = 0; i < word->getLength(); ++i) {
        const int n = uMap->mapUnicode(*word->getChar(i), buf, sizeof(buf));
        out.append(buf, n);
    }
}

static bool isUtf8OutputMap(const UnicodeMap *uMap)
{
    return uMap->isUnicode() && uMap->getEncodingName() == "UTF-8";
}

static void appendMappedUnicode(std::string &out, Unicode u, const UnicodeMap *uMap, bool utf8Map)
{
    if (utf8Map && u < 0x80) {
        out.push_back(static_cast<char>(u));
        return;
    }

    char buf[8];
    const int n = uMap->mapUnicode(u, buf, sizeof(buf));
    out.append(buf, n);
}

static void appendMappedText(std::string &out, const Unicode *u, int uLen, const UnicodeMap *uMap, bool utf8Map, bool *lastWasSeparator)
{
    for (int i = 0; i < uLen; ++i) {
        appendMappedUnicode(out, u[i], uMap, utf8Map);
        *lastWasSeparator = (u[i] < 0x80 && (u[i] == ' ' || u[i] == '\n' || u[i] == '\r' || u[i] == '\t' || u[i] == '\f' || u[i] == '\v')) || (u[i] >= 0x80 && UnicodeIsWhitespace(u[i]));
    }
}

static std::string makeMappedEOL(const UnicodeMap *uMap, EndOfLineKind textEOL, bool utf8Map)
{
    std::string out;
    switch (textEOL) {
    case eolUnix:
        appendMappedUnicode(out, 0x0a, uMap, utf8Map);
        break;
    case eolDOS:
        appendMappedUnicode(out, 0x0d, uMap, utf8Map);
        appendMappedUnicode(out, 0x0a, uMap, utf8Map);
        break;
    case eolMac:
        appendMappedUnicode(out, 0x0d, uMap, utf8Map);
        break;
    }
    return out;
}

class UnorderedTextOutputDev final : public OutputDev
{
public:
    UnorderedTextOutputDev(std::string *outA, const UnicodeMap *uMapA, bool utf8MapA) : out(outA), uMap(uMapA), utf8Map(utf8MapA) { }

    bool upsideDown() override { return true; }
    bool useDrawChar() override { return true; }
    bool interpretType3Chars() override { return false; }
    bool needNonText() override { return false; }
    bool needCharCount() override { return false; }

    void drawChar(GfxState * /*state*/, double /*x*/, double /*y*/, double /*dx*/, double /*dy*/, double /*originX*/, double /*originY*/, CharCode /*code*/, int nBytes, const Unicode *u, int uLen) override
    {
        if (actualText) {
            actualTextSawGlyph = actualTextSawGlyph || nBytes > 0;
            return;
        }
        if (!u || uLen <= 0) {
            return;
        }
        appendMappedText(*out, u, uLen, uMap, utf8Map, &lastWasSeparator);
    }

    void endString(GfxState * /*state*/) override
    {
        if (!out->empty() && !lastWasSeparator) {
            appendMappedUnicode(*out, 0x20, uMap, utf8Map);
            lastWasSeparator = true;
        }
    }

    void beginActualText(GfxState * /*state*/, const std::string &text) override
    {
        actualText = text;
        actualTextSawGlyph = false;
    }

    void endActualText(GfxState * /*state*/) override
    {
        if (actualText && actualTextSawGlyph) {
            const std::vector<Unicode> uText = TextStringToUCS4(*actualText);
            appendMappedText(*out, uText.data(), static_cast<int>(uText.size()), uMap, utf8Map, &lastWasSeparator);
        }
        actualText.reset();
        actualTextSawGlyph = false;
    }

private:
    std::string *out;
    const UnicodeMap *uMap;
    bool utf8Map;
    bool lastWasSeparator = true;
    std::optional<std::string> actualText;
    bool actualTextSawGlyph = false;
};

static constexpr EndOfLineKind defaultEndOfLine()
{
#ifdef _WIN32
    return eolDOS;
#else
    return eolUnix;
#endif
}

static int getEffectiveThreadCount(int requestedThreads, int pageCount, bool stdinInput);
static bool hasUnorderedIncompatibleOptions();
static bool renderUnorderedPages(PDFDoc *doc, const GooString &fileName, const std::optional<GooString> &ownerPW, const std::optional<GooString> &userPW, int first, int last, int nThreads, EndOfLineKind textEOL, FILE *f);
static bool renderPagesInParallel(const GooString &fileName, const std::optional<GooString> &ownerPW, const std::optional<GooString> &userPW, int first, int last, int nThreads, PageRenderMode mode, EndOfLineKind textEOL,
                                  EndOfLineHyphenMode hyphenMode, std::vector<std::string> *pageOutputs);
static FILE *openOutputFile(const GooString &textFileName, const char *mode);
static void writePageOutputs(FILE *f, const std::vector<std::string> &pageOutputs);

int main(int argc, char *argv[])
{
    std::unique_ptr<PDFDoc> doc;
    std::unique_ptr<GooString> textFileName;
    std::optional<GooString> ownerPW, userPW;
    FILE *f;
    const UnicodeMap *uMap;
    Object info;
    bool ok;
    EndOfLineKind textEOL = defaultEndOfLine();

    Win32Console win32Console(&argc, &argv);

    // parse args
    ok = parseArgs(argDesc, &argc, argv);
    if (bboxLayout) {
        bbox = true;
    }
    if (bbox) {
        htmlMeta = true;
    }
    if (colspacing <= 0 || colspacing > 10) {
        error(errCommandLine, -1, "Bogus value provided for -colspacing");
        return 99;
    }
    if (threadCount < 0) {
        error(errCommandLine, -1, "Bogus value provided for -threads");
        return 99;
    }
    if (unordered && !printEnc && !printVersion && !printHelp && hasUnorderedIncompatibleOptions()) {
        error(errCommandLine, -1, "-unordered can only be used with plain text output; incompatible with layout, raw, bbox, TSV, HTML metadata, crop/slice, cropbox, nodiag, fixed pitch, and remove-hyphens modes");
        return 99;
    }
    if (!ok || (argc < 2 && !printEnc) || argc > 3 || printVersion || printHelp) {
        fprintf(stderr, "pdftotext version %s\n", PACKAGE_VERSION);
        fprintf(stderr, "%s\n", popplerCopyright);
        fprintf(stderr, "%s\n", xpdfCopyright);
        if (!printVersion) {
            printUsage("pdftotext", "<PDF-file> [<text-file>]", argDesc);
        }
        if (printVersion || printHelp) {
            return 0;
        }
        return 99;
    }

    // read config file
    globalParams = std::make_unique<GlobalParams>();

    if (printEnc) {
        printEncodings();
        return 0;
    }

    GooString fileName(argv[1]);
    if (fixedPitch) {
        physLayout = true;
    }

    if (textEncName[0]) {
        globalParams->setTextEncoding(textEncName);
    }
    if (textEOLStr[0]) {
        if (!strcmp(textEOLStr, "unix")) {
            textEOL = eolUnix;
        } else if (!strcmp(textEOLStr, "dos")) {
            textEOL = eolDOS;
        } else if (!strcmp(textEOLStr, "mac")) {
            textEOL = eolMac;
        } else {
            fprintf(stderr, "Bad '-eol' value on command line\n");
        }
    }
    if (quiet) {
        globalParams->setErrQuiet(quiet);
    }

    EndOfLineHyphenMode hyphenMode = EndOfLineHyphenMode::RemoveAll;
    if (hyphenModeStr[0]) {
        using namespace std::string_view_literals;
        if (hyphenModeStr == "none"sv) {
            hyphenMode = EndOfLineHyphenMode::Keep;
        } else if (hyphenModeStr == "soft"sv) {
            hyphenMode = EndOfLineHyphenMode::RemoveSoft;
        } else if (hyphenModeStr == "all"sv) {
            hyphenMode = EndOfLineHyphenMode::RemoveAll;
        } else {
            error(errCommandLine, -1, "Invalid '-remove-hyphens' value");
            return 99;
        }
    }

    // get mapping to output encoding
    if (!(uMap = globalParams->getTextEncoding())) {
        error(errCommandLine, -1, "Couldn't get text encoding");
        return 99;
    }

    // open PDF file
    if (ownerPassword[0] != '\001') {
        ownerPW = GooString(ownerPassword);
    }
    if (userPassword[0] != '\001') {
        userPW = GooString(userPassword);
    }

    if (fileName.compare("-") == 0) {
        fileName = GooString("fd://0");
    }

    doc = PDFDocFactory().createPDFDoc(fileName, ownerPW, userPW);

    if (!doc->isOk()) {
        return 1;
    }

#ifdef ENFORCE_PERMISSIONS
    // check for copy permission
    if (!doc->okToCopy()) {
        error(errNotAllowed, -1, "Copying of text from this document is not allowed.");
        return 3;
    }
#endif

    // construct text file name
    if (argc == 3) {
        textFileName = std::make_unique<GooString>(argv[2]);
    } else if (fileName.compare("fd://0") == 0) {
        error(errCommandLine, -1, "You have to provide an output filename when reading from stdin.");
        return 99;
    } else {
        const char *p = fileName.c_str() + fileName.size() - 4;
        if (!strcmp(p, ".pdf") || !strcmp(p, ".PDF")) {
            textFileName = std::make_unique<GooString>(fileName.c_str(), fileName.size() - 4);
        } else {
            textFileName = fileName.copy();
        }
        textFileName->append(htmlMeta ? ".html" : ".txt");
    }

    // get page range
    if (firstPage < 1) {
        firstPage = 1;
    }
    if (lastPage < 1 || lastPage > doc->getNumPages()) {
        lastPage = doc->getNumPages();
    }
    if (lastPage < firstPage) {
        error(errCommandLine, -1, "Wrong page range given: the first page ({0:d}) can not be after the last page ({1:d}).", firstPage, lastPage);
        return 99;
    }
    const int pageCount = lastPage - firstPage + 1;
    const int nThreads = getEffectiveThreadCount(threadCount, pageCount, fileName.compare("fd://0") == 0);

    if (unordered) {
        f = openOutputFile(*textFileName, "wb");
        if (!f) {
            return 2;
        }
        const bool rendered = renderUnorderedPages(doc.get(), fileName, ownerPW, userPW, firstPage, lastPage, nThreads, textEOL, f);
        if (f != stdout) {
            fclose(f);
        }
        return rendered ? 0 : 1;
    }

    // write HTML header
    if (htmlMeta) {
        if (!textFileName->compare("-")) {
            f = stdout;
        } else {
            if (!(f = fopen(textFileName->c_str(), "wb"))) {
                error(errIO, -1, "Couldn't open text file '{0:t}'", textFileName.get());
                return 2;
            }
        }
        fputs(R"(<!DOCTYPE html PUBLIC "-//W3C//DTD XHTML 1.0 Transitional//EN" "http://www.w3.org/TR/xhtml1/DTD/xhtml1-transitional.dtd">)", f);
        fputs("<html xmlns=\"http://www.w3.org/1999/xhtml\">\n", f);
        fputs("<head>\n", f);
        info = doc->getDocInfo();
        if (info.isDict()) {
            Object obj = info.getDict()->lookup("Title");
            if (obj.isString()) {
                printInfoString(f, info.getDict(), "Title", "<title>", "</title>\n", uMap);
            } else {
                fputs("<title></title>\n", f);
            }
            printInfoString(f, info.getDict(), "Subject", R"(<meta name="Subject" content=")", "\"/>\n", uMap);
            printInfoString(f, info.getDict(), "Keywords", R"(<meta name="Keywords" content=")", "\"/>\n", uMap);
            printInfoString(f, info.getDict(), "Author", R"(<meta name="Author" content=")", "\"/>\n", uMap);
            printInfoString(f, info.getDict(), "Creator", R"(<meta name="Creator" content=")", "\"/>\n", uMap);
            printInfoString(f, info.getDict(), "Producer", R"(<meta name="Producer" content=")", "\"/>\n", uMap);
            printInfoDate(f, info.getDict(), "CreationDate", R"(<meta name="CreationDate" content=")", "\"/>\n");
            printInfoDate(f, info.getDict(), "ModDate", R"(<meta name="ModDate" content=")", "\"/>\n");
        }
        fputs("</head>\n", f);
        fputs("<body>\n", f);
        if (!bbox) {
            fputs("<pre>\n", f);
            if (f != stdout) {
                fclose(f);
            }
        }
    }

    // write text file
    if (htmlMeta && bbox) { // htmlMeta && is superfluous but makes gcc happier
        if (nThreads > 1) {
            std::vector<std::string> pageOutputs;
            if (!renderPagesInParallel(fileName, ownerPW, userPW, firstPage, lastPage, nThreads, bboxLayout ? PageRenderMode::DocBBox : PageRenderMode::WordBBox, textEOL, hyphenMode, &pageOutputs)) {
                if (f != stdout) {
                    fclose(f);
                }
                return 1;
            }
            fputs("<doc>\n", f);
            writePageOutputs(f, pageOutputs);
            fputs("</doc>\n", f);
        } else {
            TextOutputDev textOut(nullptr, physLayout, fixedPitch, rawOrder, htmlMeta, discardDiag);
            textOut.enableFastTextExtraction(true);

            if (textOut.isOk()) {
                textOut.setTextEOL(textEOL);
                textOut.setMinColSpacing1(colspacing);
                textOut.setEndOfLineHyphenMode(hyphenMode);
                if (noPageBreaks) {
                    textOut.setTextPageBreaks(false);
                }
                if (bboxLayout) {
                    printDocBBox(f, doc.get(), &textOut, firstPage, lastPage);
                } else {
                    printWordBBox(f, doc.get(), &textOut, firstPage, lastPage);
                }
            }
        }
        if (f != stdout) {
            fclose(f);
        }
    } else {

        if (tsvMode) {
            if (nThreads > 1) {
                std::vector<std::string> pageOutputs;
                if (!renderPagesInParallel(fileName, ownerPW, userPW, firstPage, lastPage, nThreads, PageRenderMode::TSV, textEOL, hyphenMode, &pageOutputs)) {
                    return 1;
                }
                f = openOutputFile(*textFileName, "wb");
                if (!f) {
                    return 2;
                }
                fputs("level\tpage_num\tpar_num\tblock_num\tline_num\tword_num\tleft\ttop\twidth\theight\tconf\ttext\n", f);
                writePageOutputs(f, pageOutputs);
                if (f != stdout) {
                    fclose(f);
                }
            } else {
                TextOutputDev textOut(nullptr, physLayout, fixedPitch, rawOrder, htmlMeta, discardDiag);
                textOut.enableFastTextExtraction(true);
                textOut.setEndOfLineHyphenMode(hyphenMode);
                if (!textFileName->compare("-")) {
                    f = stdout;
                } else {
                    if (!(f = fopen(textFileName->c_str(), "wb"))) {
                        error(errIO, -1, "Couldn't open text file '{0:t}'", textFileName.get());
                        return 2;
                    }
                }
                printTSVBBox(f, doc.get(), &textOut, firstPage, lastPage);
                if (f != stdout) {
                    fclose(f);
                }
            }
        } else {
            if (nThreads > 1) {
                std::vector<std::string> pageOutputs;
                if (!renderPagesInParallel(fileName, ownerPW, userPW, firstPage, lastPage, nThreads, PageRenderMode::Text, textEOL, hyphenMode, &pageOutputs)) {
                    return 1;
                }
                f = openOutputFile(*textFileName, htmlMeta ? "ab" : "wb");
                if (!f) {
                    return 2;
                }
                writePageOutputs(f, pageOutputs);
                if (f != stdout) {
                    fclose(f);
                }
            } else {
                TextOutputDev textOut(textFileName->c_str(), physLayout, fixedPitch, rawOrder, htmlMeta, discardDiag);
                textOut.enableFastTextExtraction(true);
                if (textOut.isOk()) {
                    textOut.setTextEOL(textEOL);
                    textOut.setMinColSpacing1(colspacing);
                    textOut.setEndOfLineHyphenMode(hyphenMode);
                    if (noPageBreaks) {
                        textOut.setTextPageBreaks(false);
                    }

                    if ((w == 0) && (h == 0) && (x == 0) && (y == 0)) {
                        doc->displayPages(&textOut, firstPage, lastPage, resolution, resolution, 0, true, false, false);
                    } else {

                        for (int page = firstPage; page <= lastPage; ++page) {
                            doc->displayPageSlice(&textOut, page, resolution, resolution, 0, true, false, false, x, y, w, h);
                        }
                    }

                } else {
                    return 2;
                }
            }
        }
    }

    // write end of HTML file
    if (htmlMeta) {
        if (!textFileName->compare("-")) {
            f = stdout;
        } else {
            if (!(f = fopen(textFileName->c_str(), "ab"))) {
                error(errIO, -1, "Couldn't open text file '{0:t}'", textFileName.get());
                return 2;
            }
        }
        if (!bbox) {
            fputs("</pre>\n", f);
        }
        fputs("</body>\n", f);
        fputs("</html>\n", f);
        if (f != stdout) {
            fclose(f);
        }
    }

    return 0;
}

static void printInfoString(FILE *f, Dict *infoDict, const char *key, const char *text1, const char *text2, const UnicodeMap *uMap)
{
    bool isUnicode;
    Unicode u;
    char buf[9];
    size_t i, n;

    Object obj = infoDict->lookup(key);
    if (obj.isString()) {
        fputs(text1, f);
        const std::string &s1 = obj.getString();
        if (s1.length() > 1 && (s1.at(0) & 0xff) == 0xfe && (s1.at(1) & 0xff) == 0xff) {
            isUnicode = true;
            i = 2;
        } else {
            isUnicode = false;
            i = 0;
        }
        while (i < obj.getString().size()) {
            if (isUnicode) {
                u = ((s1.at(i) & 0xff) << 8) | (s1.at(i + 1) & 0xff);
                i += 2;
            } else {
                u = pdfDocEncoding[s1.at(i) & 0xff];
                ++i;
            }
            n = uMap->mapUnicode(u, buf, sizeof(buf));
            buf[n] = '\0';
            const std::string myString = myXmlTokenReplace(buf);
            fputs(myString.c_str(), f);
        }
        fputs(text2, f);
    }
}

static void printInfoDate(FILE *f, Dict *infoDict, const char *key, const char *text1, const char *text2)
{
    int year, mon, day, hour, min, sec, tz_hour, tz_minute;
    char tz;

    Object obj = infoDict->lookup(key);
    if (obj.isString()) {
        const std::string &s = obj.getString();
        if (parseDateString(s, &year, &mon, &day, &hour, &min, &sec, &tz, &tz_hour, &tz_minute)) {
            fputs(text1, f);
            fprintf(f, "%04d-%02d-%02dT%02d:%02d:%02d", year, mon, day, hour, min, sec);
            if (tz_hour == 0 && tz_minute == 0) {
                fprintf(f, "Z");
            } else {
                fprintf(f, "%c%02d", tz, tz_hour);
                if (tz_minute) {
                    fprintf(f, ":%02d", tz_minute);
                }
            }
            fputs(text2, f);
        }
    }
}

static void printLine(FILE *f, const TextLine *line, const UnicodeMap *uMap, bool utf8Map)
{
    double xMin, yMin, xMax, yMax;
    double lineXMin = 0, lineYMin = 0, lineXMax = 0, lineYMax = 0;
    const TextWord *word;
    std::string wordXML;
    std::string wordText;
    std::string escapedWordText;

    for (word = line->getWords(); word; word = word->getNext()) {
        word->getBBox(&xMin, &yMin, &xMax, &yMax);

        if (lineXMin == 0 || lineXMin > xMin) {
            lineXMin = xMin;
        }
        if (lineYMin == 0 || lineYMin > yMin) {
            lineYMin = yMin;
        }
        if (lineXMax < xMax) {
            lineXMax = xMax;
        }
        if (lineYMax < yMax) {
            lineYMax = yMax;
        }

        wordText.clear();
        escapedWordText.clear();
        appendWordText(wordText, word, uMap, utf8Map);
        appendXmlTokenReplace(escapedWordText, wordText.data(), wordText.size());
        GooString::appendf(wordXML, "          <word xMin=\"{0:.6f}\" yMin=\"{1:.6f}\" xMax=\"{2:.6f}\" yMax=\"{3:.6f}\">{4:s}</word>\n", xMin, yMin, xMax, yMax, escapedWordText.c_str());
    }
    fprintf(f, "        <line xMin=\"%f\" yMin=\"%f\" xMax=\"%f\" yMax=\"%f\">\n", lineXMin, lineYMin, lineXMax, lineYMax);
    fputs(wordXML.c_str(), f);
    fputs("        </line>\n", f);
}

void printDocBBox(FILE *f, PDFDoc *doc, TextOutputDev *textOut, int first, int last)
{
    double xMin, yMin, xMax, yMax;
    const TextFlow *flow;
    const TextBlock *blk;
    const TextLine *line;
    const UnicodeMap *uMap = globalParams->getTextEncoding();
    if (!uMap) {
        return;
    }
    const bool utf8Map = uMap->isUnicode() && uMap->getEncodingName() == "UTF-8";

    fprintf(f, "<doc>\n");
    for (int page = first; page <= last; ++page) {
        const double wid = useCropBox ? doc->getPageCropWidth(page) : doc->getPageMediaWidth(page);
        const double hgt = useCropBox ? doc->getPageCropHeight(page) : doc->getPageMediaHeight(page);
        fprintf(f, "  <page width=\"%f\" height=\"%f\">\n", wid, hgt);
        doc->displayPage(textOut, page, resolution, resolution, 0, !useCropBox, useCropBox, false);
        for (flow = textOut->getFlows(); flow; flow = flow->getNext()) {
            fprintf(f, "    <flow>\n");
            for (blk = flow->getBlocks(); blk; blk = blk->getNext()) {
                blk->getBBox(&xMin, &yMin, &xMax, &yMax);
                fprintf(f, "      <block xMin=\"%f\" yMin=\"%f\" xMax=\"%f\" yMax=\"%f\">\n", xMin, yMin, xMax, yMax);
                for (line = blk->getLines(); line; line = line->getNext()) {
                    printLine(f, line, uMap, utf8Map);
                }
                fprintf(f, "      </block>\n");
            }
            fprintf(f, "    </flow>\n");
        }
        fprintf(f, "  </page>\n");
    }
    fprintf(f, "</doc>\n");
}

void printTSVBBox(FILE *f, PDFDoc *doc, TextOutputDev *textOut, int first, int last)
{
    const TextFlow *flow;
    const TextBlock *blk;
    const TextLine *line;
    const TextWord *word;
    const UnicodeMap *uMap = globalParams->getTextEncoding();
    const int pageLevel = 1;
    const int blockLevel = 3;
    const int lineLevel = 4;
    const int wordLevel = 5;
    const int metaConf = -1;
    const int wordConf = 100;

    if (!uMap) {
        return;
    }
    const bool utf8Map = uMap->isUnicode() && uMap->getEncodingName() == "UTF-8";
    fputs("level\tpage_num\tpar_num\tblock_num\tline_num\tword_num\tleft\ttop\twidth\theight\tconf\ttext\n", f);

    for (int page = first; page <= last; ++page) {
        const double wid = useCropBox ? doc->getPageCropWidth(page) : doc->getPageMediaWidth(page);
        const double hgt = useCropBox ? doc->getPageCropHeight(page) : doc->getPageMediaHeight(page);

        fprintf(f, "%d\t%d\t%d\t%d\t%d\t%d\t%f\t%f\t%f\t%f\t%d\t###PAGE###\n", pageLevel, page, 0, 0, 0, 0, 0.0, 0.0, wid, hgt, metaConf);
        doc->displayPage(textOut, page, resolution, resolution, 0, !useCropBox, useCropBox, false);

        double xMin = 0, yMin = 0, xMax = 0, yMax = 0;
        int flowNum = 0;

        for (flow = textOut->getFlows(); flow; flow = flow->getNext()) {
            // flow->getBBox(&xMin, &yMin, &xMax, &yMax);
            // fprintf(f, "%d\t%d\t%d\t%d\t%d\t%f\t%f\t%f\t%f\t\n", page,flowNum,blockNum,lineNum,wordNum,xMin,yMin,wid, hgt);

            int blockNum = 0;

            for (blk = flow->getBlocks(); blk; blk = blk->getNext()) {
                int lineNum = 0;

                blk->getBBox(&xMin, &yMin, &xMax, &yMax);
                fprintf(f, "%d\t%d\t%d\t%d\t%d\t%d\t%f\t%f\t%f\t%f\t%d\t###FLOW###\n", blockLevel, page, flowNum, blockNum, lineNum, 0, xMin, yMin, xMax - xMin, yMax - yMin, metaConf);

                for (line = blk->getLines(); line; line = line->getNext()) {
                    int wordNum = 0;

                    double lxMin = 1E+37, lyMin = 1E+37;
                    double lxMax = 0, lyMax = 0;
                    std::string lineWordsBuffer;
                    std::string wordText;

                    for (word = line->getWords(); word; word = word->getNext()) {
                        word->getBBox(&xMin, &yMin, &xMax, &yMax);
                        if (lxMin > xMin) {
                            lxMin = xMin;
                        }
                        if (lxMax < xMax) {
                            lxMax = xMax;
                        }
                        if (lyMin > yMin) {
                            lyMin = yMin;
                        }
                        if (lyMax < yMax) {
                            lyMax = yMax;
                        }

                        wordText.clear();
                        appendWordText(wordText, word, uMap, utf8Map);
                        GooString::appendf(lineWordsBuffer, "{0:d}\t{1:d}\t{2:d}\t{3:d}\t{4:d}\t{5:d}\t{6:.2f}\t{7:.2f}\t{8:.2f}\t{9:.2f}\t{10:d}\t{11:s}\n", wordLevel, page, flowNum, blockNum, lineNum, wordNum, xMin, yMin, xMax - xMin,
                                           yMax - yMin, wordConf, wordText.c_str());
                        wordNum++;
                    }

                    // Print Link Bounding Box info
                    fprintf(f, "%d\t%d\t%d\t%d\t%d\t%d\t%f\t%f\t%f\t%f\t%d\t###LINE###\n", lineLevel, page, flowNum, blockNum, lineNum, 0, lxMin, lyMin, lxMax - lxMin, lyMax - lyMin, metaConf);
                    fprintf(f, "%s", lineWordsBuffer.c_str());
                    lineNum++;
                }
                blockNum++;
            }
            flowNum++;
        }
    }
}

void printWordBBox(FILE *f, PDFDoc *doc, TextOutputDev *textOut, int first, int last)
{
    const UnicodeMap *uMap = globalParams->getTextEncoding();
    if (!uMap) {
        return;
    }
    const bool utf8Map = uMap->isUnicode() && uMap->getEncodingName() == "UTF-8";
    fprintf(f, "<doc>\n");
    for (int page = first; page <= last; ++page) {
        double wid = useCropBox ? doc->getPageCropWidth(page) : doc->getPageMediaWidth(page);
        double hgt = useCropBox ? doc->getPageCropHeight(page) : doc->getPageMediaHeight(page);
        fprintf(f, "  <page width=\"%f\" height=\"%f\">\n", wid, hgt);
        doc->displayPage(textOut, page, resolution, resolution, 0, !useCropBox, useCropBox, false);
        const std::unique_ptr<TextWordList> wordlist = textOut->makeWordList();
        const std::vector<TextWord *> &words = wordlist->getWords();

        if (words.empty()) {
            fprintf(stderr, "no word list\n");
        } else {
            std::string wordText;
            std::string escapedWordText;
            for (const TextWord *word : words) {
                double xMinA, yMinA, xMaxA, yMaxA;
                word->getBBox(&xMinA, &yMinA, &xMaxA, &yMaxA);
                wordText.clear();
                escapedWordText.clear();
                appendWordText(wordText, word, uMap, utf8Map);
                appendXmlTokenReplace(escapedWordText, wordText.data(), wordText.size());
                fprintf(f, "    <word xMin=\"%f\" yMin=\"%f\" xMax=\"%f\" yMax=\"%f\">%s</word>\n", xMinA, yMinA, xMaxA, yMaxA, escapedWordText.c_str());
            }
        }
        fprintf(f, "  </page>\n");
    }
    fprintf(f, "</doc>\n");
}

static void setStdoutBinary()
{
#if defined(_WIN32) || defined(__CYGWIN__)
    _setmode(fileno(stdout), O_BINARY);
#endif
}

static FILE *openOutputFile(const GooString &textFileName, const char *mode)
{
    if (!textFileName.compare("-")) {
        setStdoutBinary();
        return stdout;
    }
    FILE *f = fopen(textFileName.c_str(), mode);
    if (!f) {
        error(errIO, -1, "Couldn't open text file '{0:s}'", textFileName.c_str());
    }
    return f;
}

static void writePageOutputs(FILE *f, const std::vector<std::string> &pageOutputs)
{
    for (const std::string &pageOutput : pageOutputs) {
        fwrite(pageOutput.data(), 1, pageOutput.size(), f);
    }
}

static int getEffectiveThreadCount(int requestedThreads, int pageCount, bool stdinInput)
{
    if (stdinInput || pageCount <= 1) {
        return 1;
    }

    int nThreads = requestedThreads;
    if (nThreads == 0) {
        const unsigned int hardwareThreads = std::thread::hardware_concurrency();
        nThreads = hardwareThreads == 0 ? 1 : static_cast<int>(hardwareThreads);
    }
    if (nThreads < 1) {
        nThreads = 1;
    }
    if (nThreads > pageCount) {
        nThreads = pageCount;
    }
    return nThreads;
}

static bool hasUnorderedIncompatibleOptions()
{
    return bbox || bboxLayout || physLayout || rawOrder || discardDiag || htmlMeta || tsvMode || fixedPitch != 0 || x != 0 || y != 0 || w != 0 || h != 0 || useCropBox || hyphenModeStr[0] != '\0';
}

static bool renderUnorderedPage(PDFDoc *doc, int page, EndOfLineKind textEOL, std::string *out)
{
    const UnicodeMap *uMap = globalParams->getTextEncoding();
    if (!uMap) {
        return false;
    }
    const bool utf8Map = isUtf8OutputMap(uMap);

    out->clear();
    UnorderedTextOutputDev textOut(out, uMap, utf8Map);
    doc->displayPage(&textOut, page, resolution, resolution, 0, true, false, false);
    if (!noPageBreaks) {
        out->append(makeMappedEOL(uMap, textEOL, utf8Map));
    }
    return true;
}

static bool renderUnorderedPagesSequential(PDFDoc *doc, int first, int last, EndOfLineKind textEOL, FILE *f)
{
    std::string pageOutput;
    for (int page = first; page <= last; ++page) {
        if (!renderUnorderedPage(doc, page, textEOL, &pageOutput)) {
            return false;
        }
        fwrite(pageOutput.data(), 1, pageOutput.size(), f);
    }
    return true;
}

static bool renderUnorderedPagesParallel(const GooString &fileName, const std::optional<GooString> &ownerPW, const std::optional<GooString> &userPW, int first, int last, int nThreads, EndOfLineKind textEOL, FILE *f)
{
    std::atomic<int> nextPage { first };
    std::atomic<bool> failed { false };
    std::mutex writeMutex;
    std::vector<std::thread> workers;
    workers.reserve(nThreads);

    for (int i = 0; i < nThreads; ++i) {
        workers.emplace_back([&]() {
            std::unique_ptr<PDFDoc> workerDoc = PDFDocFactory().createPDFDoc(fileName, ownerPW, userPW);
            if (!workerDoc || !workerDoc->isOk()) {
                failed.store(true);
                return;
            }
#ifdef ENFORCE_PERMISSIONS
            if (!workerDoc->okToCopy()) {
                failed.store(true);
                return;
            }
#endif

            std::string pageOutput;
            while (!failed.load()) {
                const int page = nextPage.fetch_add(1);
                if (page > last) {
                    break;
                }
                if (!renderUnorderedPage(workerDoc.get(), page, textEOL, &pageOutput)) {
                    failed.store(true);
                    break;
                }
                std::lock_guard<std::mutex> lock(writeMutex);
                fwrite(pageOutput.data(), 1, pageOutput.size(), f);
            }
        });
    }

    for (std::thread &worker : workers) {
        worker.join();
    }
    return !failed.load();
}

static bool renderUnorderedPages(PDFDoc *doc, const GooString &fileName, const std::optional<GooString> &ownerPW, const std::optional<GooString> &userPW, int first, int last, int nThreads, EndOfLineKind textEOL, FILE *f)
{
    if (nThreads <= 1) {
        return renderUnorderedPagesSequential(doc, first, last, textEOL, f);
    }
    return renderUnorderedPagesParallel(fileName, ownerPW, userPW, first, last, nThreads, textEOL, f);
}

static void appendToString(void *stream, const char *text, int len)
{
    static_cast<std::string *>(stream)->append(text, len);
}

static bool renderTextPage(PDFDoc *doc, int page, EndOfLineKind textEOL, EndOfLineHyphenMode hyphenMode, std::string *out)
{
    out->clear();
    TextOutputDev textOut(&appendToString, out, physLayout, fixedPitch, rawOrder, discardDiag);
    textOut.enableFastTextExtraction(true);
    if (!textOut.isOk()) {
        return false;
    }
    textOut.setTextEOL(textEOL);
    textOut.setMinColSpacing1(colspacing);
    textOut.setEndOfLineHyphenMode(hyphenMode);
    if (noPageBreaks) {
        textOut.setTextPageBreaks(false);
    }

    if ((w == 0) && (h == 0) && (x == 0) && (y == 0)) {
        doc->displayPage(&textOut, page, resolution, resolution, 0, true, false, false);
    } else {
        doc->displayPageSlice(&textOut, page, resolution, resolution, 0, true, false, false, x, y, w, h);
    }
    return true;
}

static void appendLineBBox(std::string &out, const TextLine *line, const UnicodeMap *uMap, bool utf8Map)
{
    double xMin, yMin, xMax, yMax;
    double lineXMin = 0, lineYMin = 0, lineXMax = 0, lineYMax = 0;
    std::string wordXML;
    std::string wordText;
    std::string escapedWordText;

    for (const TextWord *word = line->getWords(); word; word = word->getNext()) {
        word->getBBox(&xMin, &yMin, &xMax, &yMax);

        if (lineXMin == 0 || lineXMin > xMin) {
            lineXMin = xMin;
        }
        if (lineYMin == 0 || lineYMin > yMin) {
            lineYMin = yMin;
        }
        if (lineXMax < xMax) {
            lineXMax = xMax;
        }
        if (lineYMax < yMax) {
            lineYMax = yMax;
        }

        wordText.clear();
        escapedWordText.clear();
        appendWordText(wordText, word, uMap, utf8Map);
        appendXmlTokenReplace(escapedWordText, wordText.data(), wordText.size());
        GooString::appendf(wordXML, "          <word xMin=\"{0:.6f}\" yMin=\"{1:.6f}\" xMax=\"{2:.6f}\" yMax=\"{3:.6f}\">{4:s}</word>\n", xMin, yMin, xMax, yMax, escapedWordText.c_str());
    }
    GooString::appendf(out, "        <line xMin=\"{0:.6f}\" yMin=\"{1:.6f}\" xMax=\"{2:.6f}\" yMax=\"{3:.6f}\">\n", lineXMin, lineYMin, lineXMax, lineYMax);
    out.append(wordXML);
    out.append("        </line>\n");
}

static bool renderDocBBoxPage(PDFDoc *doc, int page, EndOfLineKind textEOL, EndOfLineHyphenMode hyphenMode, std::string *out)
{
    const UnicodeMap *uMap = globalParams->getTextEncoding();
    if (!uMap) {
        return false;
    }
    const bool utf8Map = uMap->isUnicode() && uMap->getEncodingName() == "UTF-8";

    TextOutputDev textOut(nullptr, physLayout, fixedPitch, rawOrder, htmlMeta, discardDiag);
    textOut.enableFastTextExtraction(true);
    if (!textOut.isOk()) {
        return false;
    }
    textOut.setTextEOL(textEOL);
    textOut.setMinColSpacing1(colspacing);
    textOut.setEndOfLineHyphenMode(hyphenMode);
    if (noPageBreaks) {
        textOut.setTextPageBreaks(false);
    }

    out->clear();
    const double wid = useCropBox ? doc->getPageCropWidth(page) : doc->getPageMediaWidth(page);
    const double hgt = useCropBox ? doc->getPageCropHeight(page) : doc->getPageMediaHeight(page);
    GooString::appendf(*out, "  <page width=\"{0:.6f}\" height=\"{1:.6f}\">\n", wid, hgt);
    doc->displayPage(&textOut, page, resolution, resolution, 0, !useCropBox, useCropBox, false);
    for (const TextFlow *flow = textOut.getFlows(); flow; flow = flow->getNext()) {
        out->append("    <flow>\n");
        for (const TextBlock *blk = flow->getBlocks(); blk; blk = blk->getNext()) {
            double xMin, yMin, xMax, yMax;
            blk->getBBox(&xMin, &yMin, &xMax, &yMax);
            GooString::appendf(*out, "      <block xMin=\"{0:.6f}\" yMin=\"{1:.6f}\" xMax=\"{2:.6f}\" yMax=\"{3:.6f}\">\n", xMin, yMin, xMax, yMax);
            for (const TextLine *line = blk->getLines(); line; line = line->getNext()) {
                appendLineBBox(*out, line, uMap, utf8Map);
            }
            out->append("      </block>\n");
        }
        out->append("    </flow>\n");
    }
    out->append("  </page>\n");
    return true;
}

static bool renderWordBBoxPage(PDFDoc *doc, int page, EndOfLineKind textEOL, EndOfLineHyphenMode hyphenMode, std::string *out)
{
    const UnicodeMap *uMap = globalParams->getTextEncoding();
    if (!uMap) {
        return false;
    }
    const bool utf8Map = uMap->isUnicode() && uMap->getEncodingName() == "UTF-8";

    TextOutputDev textOut(nullptr, physLayout, fixedPitch, rawOrder, htmlMeta, discardDiag);
    textOut.enableFastTextExtraction(true);
    if (!textOut.isOk()) {
        return false;
    }
    textOut.setTextEOL(textEOL);
    textOut.setMinColSpacing1(colspacing);
    textOut.setEndOfLineHyphenMode(hyphenMode);
    if (noPageBreaks) {
        textOut.setTextPageBreaks(false);
    }

    out->clear();
    const double wid = useCropBox ? doc->getPageCropWidth(page) : doc->getPageMediaWidth(page);
    const double hgt = useCropBox ? doc->getPageCropHeight(page) : doc->getPageMediaHeight(page);
    GooString::appendf(*out, "  <page width=\"{0:.6f}\" height=\"{1:.6f}\">\n", wid, hgt);
    doc->displayPage(&textOut, page, resolution, resolution, 0, !useCropBox, useCropBox, false);
    const std::unique_ptr<TextWordList> wordlist = textOut.makeWordList();
    const std::vector<TextWord *> &words = wordlist->getWords();

    if (words.empty()) {
        fprintf(stderr, "no word list\n");
    } else {
        std::string wordText;
        std::string escapedWordText;
        for (const TextWord *word : words) {
            double xMinA, yMinA, xMaxA, yMaxA;
            word->getBBox(&xMinA, &yMinA, &xMaxA, &yMaxA);
            wordText.clear();
            escapedWordText.clear();
            appendWordText(wordText, word, uMap, utf8Map);
            appendXmlTokenReplace(escapedWordText, wordText.data(), wordText.size());
            GooString::appendf(*out, "    <word xMin=\"{0:.6f}\" yMin=\"{1:.6f}\" xMax=\"{2:.6f}\" yMax=\"{3:.6f}\">{4:s}</word>\n", xMinA, yMinA, xMaxA, yMaxA, escapedWordText.c_str());
        }
    }
    out->append("  </page>\n");
    return true;
}

static bool renderTSVPage(PDFDoc *doc, int page, EndOfLineHyphenMode hyphenMode, std::string *out)
{
    const UnicodeMap *uMap = globalParams->getTextEncoding();
    if (!uMap) {
        return false;
    }
    const bool utf8Map = uMap->isUnicode() && uMap->getEncodingName() == "UTF-8";
    const int pageLevel = 1;
    const int blockLevel = 3;
    const int lineLevel = 4;
    const int wordLevel = 5;
    const int metaConf = -1;
    const int wordConf = 100;

    TextOutputDev textOut(nullptr, physLayout, fixedPitch, rawOrder, htmlMeta, discardDiag);
    textOut.enableFastTextExtraction(true);
    textOut.setEndOfLineHyphenMode(hyphenMode);

    out->clear();
    const double wid = useCropBox ? doc->getPageCropWidth(page) : doc->getPageMediaWidth(page);
    const double hgt = useCropBox ? doc->getPageCropHeight(page) : doc->getPageMediaHeight(page);
    GooString::appendf(*out, "{0:d}\t{1:d}\t{2:d}\t{3:d}\t{4:d}\t{5:d}\t{6:.6f}\t{7:.6f}\t{8:.6f}\t{9:.6f}\t{10:d}\t###PAGE###\n", pageLevel, page, 0, 0, 0, 0, 0.0, 0.0, wid, hgt, metaConf);
    doc->displayPage(&textOut, page, resolution, resolution, 0, !useCropBox, useCropBox, false);

    double xMin = 0, yMin = 0, xMax = 0, yMax = 0;
    int flowNum = 0;
    for (const TextFlow *flow = textOut.getFlows(); flow; flow = flow->getNext()) {
        int blockNum = 0;
        for (const TextBlock *blk = flow->getBlocks(); blk; blk = blk->getNext()) {
            int lineNum = 0;
            blk->getBBox(&xMin, &yMin, &xMax, &yMax);
            GooString::appendf(*out, "{0:d}\t{1:d}\t{2:d}\t{3:d}\t{4:d}\t{5:d}\t{6:.6f}\t{7:.6f}\t{8:.6f}\t{9:.6f}\t{10:d}\t###FLOW###\n", blockLevel, page, flowNum, blockNum, lineNum, 0, xMin, yMin, xMax - xMin, yMax - yMin,
                               metaConf);

            for (const TextLine *line = blk->getLines(); line; line = line->getNext()) {
                int wordNum = 0;
                double lxMin = 1E+37, lyMin = 1E+37;
                double lxMax = 0, lyMax = 0;
                std::string lineWordsBuffer;
                std::string wordText;

                for (const TextWord *word = line->getWords(); word; word = word->getNext()) {
                    word->getBBox(&xMin, &yMin, &xMax, &yMax);
                    if (lxMin > xMin) {
                        lxMin = xMin;
                    }
                    if (lxMax < xMax) {
                        lxMax = xMax;
                    }
                    if (lyMin > yMin) {
                        lyMin = yMin;
                    }
                    if (lyMax < yMax) {
                        lyMax = yMax;
                    }

                    wordText.clear();
                    appendWordText(wordText, word, uMap, utf8Map);
                    GooString::appendf(lineWordsBuffer, "{0:d}\t{1:d}\t{2:d}\t{3:d}\t{4:d}\t{5:d}\t{6:.2f}\t{7:.2f}\t{8:.2f}\t{9:.2f}\t{10:d}\t{11:s}\n", wordLevel, page, flowNum, blockNum, lineNum, wordNum, xMin, yMin, xMax - xMin,
                                       yMax - yMin, wordConf, wordText.c_str());
                    wordNum++;
                }

                GooString::appendf(*out, "{0:d}\t{1:d}\t{2:d}\t{3:d}\t{4:d}\t{5:d}\t{6:.6f}\t{7:.6f}\t{8:.6f}\t{9:.6f}\t{10:d}\t###LINE###\n", lineLevel, page, flowNum, blockNum, lineNum, 0, lxMin, lyMin, lxMax - lxMin, lyMax - lyMin, metaConf);
                out->append(lineWordsBuffer);
                lineNum++;
            }
            blockNum++;
        }
        flowNum++;
    }
    return true;
}

static bool renderPage(PDFDoc *doc, int page, PageRenderMode mode, EndOfLineKind textEOL, EndOfLineHyphenMode hyphenMode, std::string *out)
{
    switch (mode) {
    case PageRenderMode::Text:
        return renderTextPage(doc, page, textEOL, hyphenMode, out);
    case PageRenderMode::DocBBox:
        return renderDocBBoxPage(doc, page, textEOL, hyphenMode, out);
    case PageRenderMode::WordBBox:
        return renderWordBBoxPage(doc, page, textEOL, hyphenMode, out);
    case PageRenderMode::TSV:
        return renderTSVPage(doc, page, hyphenMode, out);
    }
    return false;
}

static bool renderPagesInParallel(const GooString &fileName, const std::optional<GooString> &ownerPW, const std::optional<GooString> &userPW, int first, int last, int nThreads, PageRenderMode mode, EndOfLineKind textEOL,
                                  EndOfLineHyphenMode hyphenMode, std::vector<std::string> *pageOutputs)
{
    const int pageCount = last - first + 1;
    pageOutputs->clear();
    pageOutputs->resize(pageCount);

    std::atomic<int> nextPage { first };
    std::atomic<bool> failed { false };
    std::vector<std::thread> workers;
    workers.reserve(nThreads);

    for (int i = 0; i < nThreads; ++i) {
        workers.emplace_back([&]() {
            std::unique_ptr<PDFDoc> workerDoc = PDFDocFactory().createPDFDoc(fileName, ownerPW, userPW);
            if (!workerDoc || !workerDoc->isOk()) {
                failed.store(true);
                return;
            }
#ifdef ENFORCE_PERMISSIONS
            if (!workerDoc->okToCopy()) {
                failed.store(true);
                return;
            }
#endif

            while (!failed.load()) {
                const int page = nextPage.fetch_add(1);
                if (page > last) {
                    break;
                }
                std::string pageOutput;
                if (!renderPage(workerDoc.get(), page, mode, textEOL, hyphenMode, &pageOutput)) {
                    failed.store(true);
                    break;
                }
                (*pageOutputs)[page - first] = std::move(pageOutput);
            }
        });
    }

    for (std::thread &worker : workers) {
        worker.join();
    }
    return !failed.load();
}
