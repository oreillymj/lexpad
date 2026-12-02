// Loading of Notepad++'s langs.xml, stylers.xml / themes and APIs/*.xml (GMarkup based)
#include "app.h"
#include <cstring>
#include <cstdlib>

// Same table as Notepad++'s ScintillaEditView::_langNameInfoArray
static const std::vector<LangInfo> kLangs = {
	{"normal", "Normal text", "Normal text file", "null"},
	{"php", "PHP", "PHP Hypertext Preprocessor file", "phpscript"},
	{"c", "C", "C source file", "cpp"},
	{"cpp", "C++", "C++ source file", "cpp"},
	{"cs", "C#", "C# source file", "cpp"},
	{"objc", "Objective-C", "Objective-C source file", "objc"},
	{"java", "Java", "Java source file", "cpp"},
	{"rc", "RC", "Windows Resource file", "cpp"},
	{"html", "HTML", "Hyper Text Markup Language file", "hypertext"},
	{"xml", "XML", "eXtensible Markup Language file", "xml"},
	{"makefile", "Makefile", "Makefile", "makefile"},
	{"pascal", "Pascal", "Pascal source file", "pascal"},
	{"batch", "Batch", "Batch file", "batch"},
	{"ini", "ini", "MS ini file", "props"},
	{"nfo", "NFO", "MSDOS Style/ASCII Art", "null"},
	{"asp", "ASP", "Active Server Pages script file", "hypertext"},
	{"sql", "SQL", "Structured Query Language file", "sql"},
	{"vb", "Visual Basic", "Visual Basic file", "vb"},
	{"javascript", "Embedded JS", "Embedded JavaScript", "cpp"},
	{"css", "CSS", "Cascade Style Sheets File", "css"},
	{"perl", "Perl", "Perl source file", "perl"},
	{"python", "Python", "Python file", "python"},
	{"lua", "Lua", "Lua source File", "lua"},
	{"tex", "TeX", "TeX file", "tex"},
	{"fortran", "Fortran free form", "Fortran free form source file", "fortran"},
	{"bash", "Shell", "Unix script file", "bash"},
	{"actionscript", "ActionScript", "Flash ActionScript file", "cpp"},
	{"nsis", "NSIS", "Nullsoft Scriptable Install System script file", "nsis"},
	{"tcl", "TCL", "Tool Command Language file", "tcl"},
	{"lisp", "Lisp", "List Processing language file", "lisp"},
	{"scheme", "Scheme", "Scheme file", "lisp"},
	{"asm", "Assembly", "Assembly language source file", "asm"},
	{"diff", "Diff", "Diff file", "diff"},
	{"props", "Properties file", "Properties file", "props"},
	{"postscript", "PostScript", "PostScript file", "ps"},
	{"ruby", "Ruby", "Ruby file", "ruby"},
	{"smalltalk", "Smalltalk", "Smalltalk file", "smalltalk"},
	{"vhdl", "VHDL", "VHSIC Hardware Description Language file", "vhdl"},
	{"kix", "KiXtart", "KiXtart file", "kix"},
	{"autoit", "AutoIt", "AutoIt", "au3"},
	{"caml", "CAML", "Categorical Abstract Machine Language", "caml"},
	{"ada", "Ada", "Ada file", "ada"},
	{"verilog", "Verilog", "Verilog file", "verilog"},
	{"matlab", "MATLAB", "MATrix LABoratory", "matlab"},
	{"haskell", "Haskell", "Haskell", "haskell"},
	{"inno", "Inno Setup", "Inno Setup script", "inno"},
	{"cmake", "CMake", "CMake file", "cmake"},
	{"yaml", "YAML", "YAML Ain't Markup Language", "yaml"},
	{"cobol", "COBOL", "COmmon Business Oriented Language", "COBOL"},
	{"gui4cli", "Gui4Cli", "Gui4Cli file", "gui4cli"},
	{"d", "D", "D programming language", "d"},
	{"powershell", "PowerShell", "Windows PowerShell", "powershell"},
	{"r", "R", "R programming language", "r"},
	{"jsp", "JSP", "JavaServer Pages script file", "hypertext"},
	{"coffeescript", "CoffeeScript", "CoffeeScript file", "coffeescript"},
	{"json", "json", "JSON file", "json"},
	{"javascript.js", "JavaScript", "JavaScript file", "cpp"},
	{"fortran77", "Fortran fixed form", "Fortran fixed form source file", "f77"},
	{"baanc", "BaanC", "BaanC File", "baan"},
	{"srec", "S-Record", "Motorola S-Record binary data", "srec"},
	{"ihex", "Intel HEX", "Intel HEX binary data", "ihex"},
	{"tehex", "Tektronix extended HEX", "Tektronix extended HEX binary data", "tehex"},
	{"swift", "Swift", "Swift file", "cpp"},
	{"asn1", "ASN.1", "Abstract Syntax Notation One file", "asn1"},
	{"avs", "AviSynth", "AviSynth scripts files", "avs"},
	{"blitzbasic", "BlitzBasic", "BlitzBasic file", "blitzbasic"},
	{"purebasic", "PureBasic", "PureBasic file", "purebasic"},
	{"freebasic", "FreeBasic", "FreeBasic file", "freebasic"},
	{"csound", "Csound", "Csound file", "csound"},
	{"erlang", "Erlang", "Erlang file", "erlang"},
	{"escript", "ESCRIPT", "ESCRIPT file", "escript"},
	{"forth", "Forth", "Forth file", "forth"},
	{"latex", "LaTeX", "LaTeX file", "latex"},
	{"mmixal", "MMIXAL", "MMIXAL file", "mmixal"},
	{"nim", "Nim", "Nim file", "nimrod"},
	{"nncrontab", "Nncrontab", "extended crontab file", "nncrontab"},
	{"oscript", "OScript", "OScript source file", "oscript"},
	{"rebol", "REBOL", "REBOL file", "rebol"},
	{"registry", "registry", "registry file", "registry"},
	{"rust", "Rust", "Rust file", "rust"},
	{"spice", "Spice", "spice file", "spice"},
	{"txt2tags", "txt2tags", "txt2tags file", "txt2tags"},
	{"visualprolog", "Visual Prolog", "Visual Prolog file", "visualprolog"},
	{"typescript", "TypeScript", "TypeScript file", "cpp"},
	{"json5", "json5", "JSON5 file", "json"},
	{"mssql", "mssql", "Microsoft Transact-SQL (SQL Server) file", "mssql"},
	{"gdscript", "GDScript", "GDScript file", "gdscript"},
	{"hollywood", "Hollywood", "Hollywood script", "hollywood"},
	{"go", "Go", "Go source file", "cpp"},
	{"raku", "Raku", "Raku source file", "raku"},
	{"toml", "TOML", "Tom's Obvious Minimal Language file", "toml"},
	{"sas", "SAS", "SAS file", "sas"},
	{"errorlist", "ErrorList", "ErrorList file", "errorlist"},
	{"escseq", "EscapeSequence (ANSI)", "Escape Sequence (ANSI) file", "escseq"},
	{"fcST", "Structured Text", "IEC 61131-3 Structured Text file", "fcST"},
};

const std::vector<LangInfo>& lang_table() { return kLangs; }

const LangInfo* lang_info(const std::string& name)
{
	for (const auto& l : kLangs)
		if (name == l.name) return &l;
	return nullptr;
}

const StyleDef* Theme::global_style(const char* name) const
{
	for (const auto& s : global)
		if (s.name == name) return &s;
	return nullptr;
}

namespace {

const char* attr(const gchar** n, const gchar** v, const char* key)
{
	for (; *n; ++n, ++v)
		if (!strcmp(*n, key)) return *v;
	return nullptr;
}
std::string sattr(const gchar** n, const gchar** v, const char* key)
{
	const char* a = attr(n, v, key);
	return a ? a : "";
}

std::string squeeze(const std::string& s)
{
	std::string out;
	bool space = false;
	for (char c : s) {
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { space = !out.empty(); continue; }
		if (space) { out += ' '; space = false; }
		out += c;
	}
	return out;
}

bool parse_file(const std::string& path, const GMarkupParser& p, void* ud)
{
	gchar* buf = nullptr;
	gsize len = 0;
	if (!g_file_get_contents(path.c_str(), &buf, &len, nullptr)) return false;
	const char* start = buf;
	if (len >= 3 && (unsigned char)buf[0] == 0xEF && (unsigned char)buf[1] == 0xBB && (unsigned char)buf[2] == 0xBF) {
		start += 3;
		len -= 3;
	}
	GMarkupParseContext* ctx = g_markup_parse_context_new(&p, (GMarkupParseFlags)0, ud, nullptr);
	GError* err = nullptr;
	bool ok = g_markup_parse_context_parse(ctx, start, len, &err) && g_markup_parse_context_end_parse(ctx, &err);
	if (!ok) {
		g_warning("Error parsing %s: %s", path.c_str(), err ? err->message : "?");
		g_clear_error(&err);
	}
	g_markup_parse_context_free(ctx);
	g_free(buf);
	return ok;
}

// ---- langs.xml
struct LangCtx { std::vector<LangDef>* out; int cur = -1; std::string kw, text; bool inKw = false; };

void lang_start(GMarkupParseContext*, const gchar* el, const gchar** n, const gchar** v, gpointer ud, GError**)
{
	auto* c = static_cast<LangCtx*>(ud);
	if (!strcmp(el, "Language")) {
		LangDef d;
		d.name = sattr(n, v, "name");
		d.ext = sattr(n, v, "ext");
		d.commentLine = sattr(n, v, "commentLine");
		d.commentStart = sattr(n, v, "commentStart");
		d.commentEnd = sattr(n, v, "commentEnd");
		c->out->push_back(d);
		c->cur = (int)c->out->size() - 1;
	} else if (!strcmp(el, "Keywords") && c->cur >= 0) {
		c->kw = sattr(n, v, "name");
		c->text.clear();
		c->inKw = true;
	}
}
void lang_end(GMarkupParseContext*, const gchar* el, gpointer ud, GError**)
{
	auto* c = static_cast<LangCtx*>(ud);
	if (!strcmp(el, "Keywords") && c->inKw) {
		(*c->out)[c->cur].keywords[c->kw] = squeeze(c->text);
		c->inKw = false;
	} else if (!strcmp(el, "Language")) {
		c->cur = -1;
	}
}
void lang_text(GMarkupParseContext*, const gchar* t, gsize len, gpointer ud, GError**)
{
	auto* c = static_cast<LangCtx*>(ud);
	if (c->inKw) c->text.append(t, len);
}

// ---- stylers.xml / themes
struct ThCtx { Theme* th; LexerStyle* cur = nullptr; bool inGlobal = false; StyleDef* st = nullptr; std::string text; };

void th_start(GMarkupParseContext*, const gchar* el, const gchar** n, const gchar** v, gpointer ud, GError**)
{
	auto* c = static_cast<ThCtx*>(ud);
	if (!strcmp(el, "LexerType")) {
		std::string name = sattr(n, v, "name");
		c->cur = &c->th->lexers[name];
		c->cur->name = name;
		c->cur->desc = sattr(n, v, "desc");
		c->cur->ext = sattr(n, v, "ext");
	} else if (!strcmp(el, "GlobalStyles")) {
		c->inGlobal = true;
	} else if ((!strcmp(el, "WordsStyle") && c->cur) || (!strcmp(el, "WidgetStyle") && c->inGlobal)) {
		StyleDef s;
		s.name = sattr(n, v, "name");
		s.id = atoi(sattr(n, v, "styleID").c_str());
		s.fg = sattr(n, v, "fgColor");
		s.bg = sattr(n, v, "bgColor");
		s.font = sattr(n, v, "fontName");
		s.kwClass = sattr(n, v, "keywordClass");
		std::string fs = sattr(n, v, "fontStyle");
		s.fontStyle = fs.empty() ? -1 : atoi(fs.c_str());
		std::string sz = sattr(n, v, "fontSize");
		s.fontSize = sz.empty() ? 0 : atoi(sz.c_str());
		auto& vec = c->inGlobal ? c->th->global : c->cur->styles;
		vec.push_back(s);
		c->st = &vec.back();
		c->text.clear();
	}
}
void th_end(GMarkupParseContext*, const gchar* el, gpointer ud, GError**)
{
	auto* c = static_cast<ThCtx*>(ud);
	if ((!strcmp(el, "WordsStyle") || !strcmp(el, "WidgetStyle")) && c->st) {
		c->st->userKw = squeeze(c->text);
		c->st = nullptr;
	} else if (!strcmp(el, "LexerType")) {
		c->cur = nullptr;
	} else if (!strcmp(el, "GlobalStyles")) {
		c->inGlobal = false;
	}
}
void th_text(GMarkupParseContext*, const gchar* t, gsize len, gpointer ud, GError**)
{
	auto* c = static_cast<ThCtx*>(ud);
	if (c->st) c->text.append(t, len);
}

// ---- APIs
struct ApiCtx { ApiData* a; std::string kw; ApiFunc* f = nullptr; };

void api_start(GMarkupParseContext*, const gchar* el, const gchar** n, const gchar** v, gpointer ud, GError**)
{
	auto* c = static_cast<ApiCtx*>(ud);
	if (!strcmp(el, "Environment")) {
		c->a->ignoreCase = sattr(n, v, "ignoreCase") == "yes";
		if (attr(n, v, "startFunc")) c->a->startFunc = sattr(n, v, "startFunc");
		if (attr(n, v, "stopFunc")) c->a->stopFunc = sattr(n, v, "stopFunc");
		if (attr(n, v, "paramSeparator")) c->a->paramSep = sattr(n, v, "paramSeparator");
	} else if (!strcmp(el, "KeyWord")) {
		std::string name = sattr(n, v, "name");
		c->a->words.push_back(name);
		c->kw = sattr(n, v, "func") == "yes" ? name : "";
	} else if (!strcmp(el, "Overload") && !c->kw.empty()) {
		auto& vec = c->a->funcs[c->kw];
		vec.push_back({sattr(n, v, "retVal"), "", sattr(n, v, "descr")});
		c->f = &vec.back();
	} else if (!strcmp(el, "Param") && c->f) {
		if (!c->f->params.empty()) c->f->params += c->a->paramSep + " ";
		c->f->params += sattr(n, v, "name");
	}
}
void api_end(GMarkupParseContext*, const gchar* el, gpointer ud, GError**)
{
	auto* c = static_cast<ApiCtx*>(ud);
	if (!strcmp(el, "Overload")) c->f = nullptr;
	else if (!strcmp(el, "KeyWord")) c->kw.clear();
}

} // namespace

bool load_langs(const std::string& path, std::vector<LangDef>& out)
{
	LangCtx c{&out};
	GMarkupParser p = {lang_start, lang_end, lang_text, nullptr, nullptr};
	parse_file(path, p, &c);
	return !out.empty();
}

bool load_theme(const std::string& path, Theme& out)
{
	out = Theme();
	out.path = path;
	ThCtx c{&out};
	GMarkupParser p = {th_start, th_end, th_text, nullptr, nullptr};
	parse_file(path, p, &c);
	return !out.global.empty() || !out.lexers.empty();
}

bool load_api(const std::string& path, ApiData& out)
{
	out.loaded = true;
	ApiCtx c{&out};
	GMarkupParser p = {api_start, api_end, nullptr, nullptr, nullptr};
	return parse_file(path, p, &c);
}
