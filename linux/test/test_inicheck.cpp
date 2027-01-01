// Unit test of BonDriverProxyEx/IniCheck.h. argv[1] = sample ini of the repository.
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <windows.h>
#include <tchar.h>
#include "IniCheck.h"

static int failures = 0;

static std::vector<inicheck::Issue> run(const std::string &text, bool b25Dll = false) {
    inicheck::Env env;
    static const std::set<std::string> files = { "a.dll", "b.dll", "c.dll", "C:\\dir\\a.dll", "B61Decoder.dll", "card.dll" };
    env.fileExists = [](const std::string &p) { return files.count(p) != 0; };
    env.b25Dll = b25Dll;
    return inicheck::check(text, env);
}

// exactly one issue of the given severity on the given line, containing `word`
static void expect(int caseLine, const std::string &text, bool error, int line, const char *word, bool b25Dll = false) {
    const auto r = run(text, b25Dll);
    if (r.size() == 1 && r[0].error == error && r[0].line == line && r[0].message.find(word) != std::string::npos) return;
    std::printf("FAIL case at line %d:\n%s", caseLine, inicheck::format(r).c_str());
    ++failures;
}

static void clean(int caseLine, const std::string &text) {
    const auto r = run(text);
    if (r.empty()) return;
    std::printf("FAIL case at line %d (expected no issue):\n%s", caseLine, inicheck::format(r).c_str());
    ++failures;
}

#define ERR(text, line, word) expect(__LINE__, text, true, line, word)
#define WARN(text, line, word) expect(__LINE__, text, false, line, word)
#define CLEAN(text) clean(__LINE__, text)

int main(int argc, char **argv) {
    const std::string bd = "[BONDRIVER]\n00=G;a.dll\n";          // 2 lines
    CLEAN(bd);
    CLEAN("\r\n; comment\r\n[OPTION]\r\nPORT=1192\r\nB25=1 ; ok for numbers\r\n" + bd);
    CLEAN("[BONDRIVER]\nDIR_PATH=C:\\dir\n00=G;a.dll\n");
    CLEAN(bd + "[TYPE]\nG=GR,BS ; comment\n[PUBLISH]\nALL=GR ; comment\n");
    CLEAN("[CardReader]\nDll=\nName=\nB1Name=\n[CAS]\n000AFFFF=B1\n" + bd);

    ERR("\xEF\xBB\xBF[OPTION]\n" + bd, 1, "BOM");
    ERR("", 0, "[BONDRIVER]");
    ERR("[BONDRIVER]\n", 1, "00=");
    ERR("[BONDRIVER]\n00=G;a.dll;x.dll\n", 2, "x.dll");
    ERR("[BONDRIVER]\n00=G;a.dll\n02=H;b.dll\n", 3, "01");
    ERR("[BONDRIVER]\n00=G;a.dll\n1=H;b.dll\n", 3, "2 桁");
    WARN("[BONDRIVER]\n00=G;a.dll;\n", 2, "行末の ;");
    WARN("[BONDRIVER]\n00=G;a.dll;;b.dll\n", 2, "続いて");
    WARN("[BONDRIVER]\n00=G;a.dll;b.dll;a.dll;b.dll;a.dll\n", 2, "a.dll,b.dll");
    ERR("[BONDRIVER]\n00=G;a.dll ; memo\n01=H;b.dll\n", 2, "空白") ;
    ERR("[BONDRIVER]\n00=G\n", 2, "BonDriver の指定がありません");
    ERR("[BONDRIVER]\n00=G;a.dll\n01=G;b.dll\n", 3, "重複");
    const char *bond = "[BONDRIVER]\n00=CAS;a.dll;b.dll;c.dll\n[BOND]\n";
    WARN((std::string(bond) + "BS8K=CAS;29Ch/RAW,30Ch/RAW,,31Ch/RAW\n").c_str(), 4, "余分");
    ERR((std::string(bond) + "BS8K=NONE;1,2,3\n").c_str(), 4, "公開名にもありません");
    ERR((std::string(bond) + "BS8K=CAS;29Ch/RAW\n").c_str(), 4, "2 から 8 本");
    ERR((std::string(bond) + "CAS=CAS;a,b,c\n").c_str(), 4, "グループ名と同じ");
    WARN("[BONDRIVER]\n00=G;a.dll;a.dll\n", 2, "2 回以上指定");
    ERR(bd + "[BONDRIVER]\n", 3, "2 回");
    WARN(bd + "00=G;b.dll\n", 3, "2 回あります");
    ERR("[OPTION]\nPORT=1192 ; memo\n" + bd, 2, "PORT");
    ERR("[OPTION]\nPORT=70000\n" + bd, 2, "PORT");
    CLEAN("[OPTION]\nPORT=1193, 1195,1200\n" + bd);
    ERR("[OPTION]\nPORT=1193,abc\n" + bd, 2, "PORT");
    ERR("[OPTION]\nPORT=1193,1193\n" + bd, 2, "PORT");
    ERR("[OPTION]\nPORT=,\n" + bd, 2, "PORT");
    ERR("[OPTION]\nB25=yes\n" + bd, 2, "数字");
    ERR("[OPTION]\nB25=2\n" + bd, 2, "範囲");
    WARN("[OPTION]\nPROT=1192\n" + bd, 2, "知らない項目");
    WARN("[OPTIONS]\n" + bd, 1, "知らないセクション");
    WARN("[OPTION]\nPORT 1192\n" + bd, 2, "=");
    ERR("[OPTION\n" + bd, 1, "]");
    ERR("[SYSTEM]\nPROCESSPRIORITY=HIGH ; memo\n" + bd, 2, "PROCESSPRIORITY");
    ERR("[SYSTEM]\nTSPACKET_BUFSIZE=10\n" + bd, 2, "範囲");
    ERR("[CardReader]\nDll=none.dll\n" + bd, 2, "none.dll");
    WARN("[CAS]\n000A=B1\n" + bd, 2, "[CAS]");
    WARN(bd + "[TYPE]\nH=GR\n", 4, "グループ名にありません");
    ERR(bd + "[TYPE]\nG=GR,XX\n", 4, "XX");
    ERR(bd + "[PUBLISH]\nALL=GR,8K\n", 4, "8K");
    ERR(bd + "[TYPE]\nG=GR\n[PUBLISH]\nSAT=BS,CS\n", 6, "受けられる");
    WARN(bd + "[PUBLISH]\nG=GR\n", 4, "グループ名と同じ");
    expect(__LINE__, "[OPTION]\nB25=1\n" + bd, true, 2, "B25Decoder.dll", true);

    if (argc > 1) {
        std::ifstream f(argv[1], std::ios::binary);
        std::stringstream s;
        s << f.rdbuf();
        std::string text = s.str();
        inicheck::Env env;
        env.fileExists = [](const std::string &) { return true; };
        const auto r = inicheck::check(text, env);
        if (text.empty() || !r.empty()) {
            std::printf("FAIL: sample ini (%zu bytes)\n%s", text.size(), inicheck::format(r).c_str());
            ++failures;
        }
    }
    std::printf(failures ? "%d ini check cases FAILED\n" : "ini check cases passed\n", failures);
    return failures ? 1 : 0;
}
