%option prefix="VL"
%option never-interactive
%option nounput

%{
/*
 * Copyright (c) 1998-2025 Stephen Williams (steve@icarus.com)
 *
 *    This source code is free software; you can redistribute it
 *    and/or modify it in source code form under the terms of the GNU
 *    General Public License as published by the Free Software
 *    Foundation; either version 2 of the License, or (at your option)
 *    any later version.
 *
 *    This program is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

# include "config.h"

      //# define YYSTYPE lexval

# include  <climits>
# include  <cstdarg>
# include  <iostream>
# include  "compiler.h"
# include  "parse_misc.h"
# include  "parse_api.h"
# include  "parse.h"
# include  <cctype>
# include  <cerrno>
# include  <cstring>
# include  "lexor_keyword.h"
# include  "discipline.h"
# include  "coverage_hash.h"
# include  <string>
# include  <list>

using namespace std;

static coverage_hash coverage_input_hash;

string lexor_coverage_input_fingerprint()
{
      return coverage_input_hash.hex();
}

// Keep Flex's noninteractive read and hash its input, including on-demand
// library sources and the output of preprocessing pipes.
# define YY_INPUT(buf, result, max_size) do { \
      errno = 0; \
      while ((result = fread(buf, 1, max_size, yyin)) == 0 && ferror(yyin)) { \
	    if (errno != EINTR) YY_FATAL_ERROR("input in flex scanner failed"); \
	    errno = 0; \
	    clearerr(yyin); \
      } \
      coverage_input_hash.add(buf, result); \
} while (0)

/* Nettype probes live in pform.cc. Keep these declarations local until the
 * legacy parse_misc interface is split into type-specific scanner hooks. */
extern nettype_t* pform_test_nettype_identifier(const YYLTYPE&loc,
                                                const char*txt);
extern nettype_t* pform_test_nettype_identifier(PPackage*pkg,
                                                const char*txt);
extern bool pform_in_compilation_unit_scope();
extern bool pform_in_task_function_scope();
extern void pform_record_fsm_pragma(const YYLTYPE&, const std::string&);

static std::string fsm_pragma_comment;
static YYLTYPE fsm_pragma_loc;

/* Each token's ordinal, kept in the otherwise unused column fields, orders
   tokens within a statement (the parser binds a queue index `$' to the
   innermost brackets around it). */
static int lexor_token_ordinal = 0;

/* Real 1-based source columns, kept separately from the ordinal-bearing
   column fields above.  A token whose text was assembled with yymore()
   (string and line-comment bodies) or remapped by a source-line directive
   has no faithful column, so tracking resumes at the next physical
   newline. */
static int lexor_column = 1;
static bool lexor_column_known = false;

/* A REJECT'ed rule runs YY_USER_ACTION again for the same token start.  The
   column scan must not advance twice for it, so remember where the current
   token started and restore that before measuring the replacement match. */
static const char*lexor_attempt_text = 0;
static int lexor_attempt_line = 0;
static int lexor_attempt_column = 1;
static bool lexor_attempt_known = false;

static void lexor_update_columns(void)
{
      /* A REJECT'ed rule or a yymore() continuation starts a new match at
	 the same text, so measure from where that attempt began rather than
	 from an already advanced column. */
      if (lexor_attempt_text == yytext
	  && lexor_attempt_line == yylloc.first_line) {
	    lexor_column = lexor_attempt_column;
	    lexor_column_known = lexor_attempt_known;
      } else {
	    lexor_attempt_text = yytext;
	    lexor_attempt_line = yylloc.first_line;
	    lexor_attempt_column = lexor_column;
	    lexor_attempt_known = lexor_column_known;
      }
      bool spans_lines = memchr(yytext, '\n', yyleng) != 0;
      bool ends_newline = yyleng > 0 && yytext[yyleng-1] == '\n';
      if (lexor_column_known && !spans_lines) {
	    yylloc.first_col = lexor_column;
	    yylloc.last_col = lexor_column + (int)yyleng - 1;
	    lexor_column += (int)yyleng;
      } else {
	    yylloc.first_col = yylloc.last_col = -1;
	    lexor_column_known = false;
      }
      if (ends_newline) {
	    lexor_column = 1;
	    lexor_column_known = true;
	    lexor_attempt_text = 0;
      }
}

# define YY_USER_INIT do { reset_lexor(); yylloc.lexical_pos = 0; yylloc.source_start_line = 0; } while (0);
# define YY_USER_ACTION do { \
      if (pending_source_close_token) { \
            int token__ = pending_source_close_token; \
            pending_source_close_token = 0; \
            yyless(0); \
            lexor_column_known = false; \
            yylloc.first_col = yylloc.last_col = -1; \
            return token__; \
      } \
      bool remapped__ = pending_source_location; \
      apply_pending_source_location(); \
      if (remapped__) lexor_column_known = false; \
      yylloc.first_column = yylloc.last_column = ++lexor_token_ordinal; \
      /* Tokens do not span source lines; empty rules inherit last_line\
	 from the preceding symbol, so keep it meaningful. */ \
      yylloc.last_line = yylloc.first_line; \
      lexor_update_columns(); \
} while (0);
# define yylval VLlval

# define YY_NO_INPUT

/*
 * Lexical location information is passed in the yylloc variable to th
 * parser. The file names, strings, are kept in a list so that I can
 * re-use them. The set_file_name function will return a pointer to
 * the name as it exists in the list (and delete the passed string.)
 * If the name is new, it will be added to the list.
 */
extern YYLTYPE yylloc;

char* yytext_string_filter(const char*str, size_t str_len,
			  bool preserve_newlines = false)
{
      if (str == 0) return 0;
      char*buf = new char[str_len+1];
      size_t didx = 0;
      for (size_t sidx = 0 ; sidx < str_len ; sidx += 1, didx += 1) {
	    if (str[sidx] == 0) {
		  VLerror(yylloc, "error: Found nil (\\000) in string literal, replacing with space (\\015) character.");
		  buf[didx] = ' ';
	    } else if (str[sidx] == '\\') { /* Skip \\\n */
		  if ((sidx+1 < str_len) && (str[sidx+1] == '\n')) {
			sidx += 1;
			didx -= 1;
		  } else if (preserve_newlines && (sidx+1 < str_len)
		             && (str[sidx+1] == '\\')) {
			/* In a triple-quoted string, a backslash pair escapes itself.
			 * Do not let its second backslash also escape a following newline. */
			buf[didx] = str[sidx];
			buf[didx+1] = str[sidx+1];
			sidx += 1;
			didx += 1;
		  } else {
			buf[didx] = str[sidx];
		  }
	    } else if (str[sidx] == '\n' && !preserve_newlines) {
		  /* bare newline from macro stringification */
		  buf[didx] = ' ';
	    } else {
		  buf[didx] = str[sidx];
	    }
      }
      buf[didx] = 0;
      return buf;
}

char* strdupnew(char const *str)
{
       return str ? strcpy(new char [strlen(str)+1], str) : NULL;
}

static const char* set_file_name(char*text)
{
      perm_string path = filename_strings.make(text);
      delete[]text;

	/* Check this file name with the list of library file
	   names. If there is a match, then turn on the
	   pform_library_flag. This is how the parser knows that
	   modules declared in this file are library modules. */
      pform_library_flag = library_file_map[path];
      return path;
}

void reset_lexor();
static void line_directive();
static bool line_directive2();
static void reset_all();

/* A `library' or `include' statement of a library map file (IEEE 1800
   33.3.1) is collected whole: a file path such as ./*.vg is not made of
   Verilog tokens. */
static std::string libmap_text;
static bool libmap_is_include = false;
static YYLTYPE libmap_loc;

static bool pending_source_location = false;
static const char*pending_source_file = nullptr;
static unsigned pending_source_line = 0;
static int pending_source_close_token = 0;

static void apply_pending_source_location()
{
      if (!pending_source_location)
            return;
      yylloc.text = pending_source_file;
      yylloc.first_line = pending_source_line;
      pending_source_location = false;
      pending_source_file = nullptr;
      pending_source_line = 0;
      /* The physical text no longer maps to these columns. */
      lexor_column_known = false;
}

verinum*make_unsized_binary(const char*txt);
verinum*make_undef_highz_dec(const char*txt);
verinum*make_unsized_dec(const char*txt);
verinum*make_unsized_octal(const char*txt);
verinum*make_unsized_hex(const char*txt);

static int dec_buf_div2(char *buf);

static int get_timescale_scale(const char*cp);
static int get_timescale_const(int scale, const char*units);

static void process_ucdrive(const char*txt);

static list<int> keyword_mask_stack;

static int comment_enter;
static bool in_module = false;
static bool in_UDP = false;
/* `function name' and `function class_name::new' both begin with an
 * IDENTIFIER when the name is not yet known as a type. The parser needs the
 * former to reduce an implicit return type, while the latter must retain the
 * scoped-constructor path. Track this narrow header context so the two source
 * forms get distinct tokens without changing their identifier values. */
static bool in_function_header = false;
static bool scoped_function_header_name = false;
static bool ordinary_function_header_name = false;
/* A packed assertion-local declaration followed by an internal clock starts
 * with the otherwise ambiguous token stream
 *
 *     property name ; logic [packed-dimensions] local ; @(...)
 *
 * Track the named property/sequence header through an optional formal list
 * and give the first body `logic' a private parser token. This is the same
 * conflict-neutral strategy used above for an untyped function header; all
 * ordinary `logic' declarations and casts retain K_logic. */
static unsigned sva_named_decl_header = 0;
/* IEEE 1800-2023 7.12 (array methods) and 19.5.1.1 (covergroup bins):
   `item' is the default iterator inside a `with (...)' clause, local to
   that expression, so it hides a visible type of the same name (a class
   named `item' is common in testbenches). Count the clause's parens;
   `item::' and `item #(' still name the type. */
static bool with_clause_pending = false;
static unsigned with_clause_depth = 0;
static bool item_names_type_here = false;
bool in_celldefine = false;
UCDriveType uc_drive = UCD_NONE;
static int ts_state = 0;
static int ts_scale = 0;
static int ts_unit = 0;
static int ts_prec = 0;

/*
 * The parser sometimes needs to indicate to the lexor that the next
 * identifier needs to be understood in the context of a package. The
 * parser feeds back that left context with calls to the
 * lex_in_package_scope.
 */
static PPackage* in_package_scope = 0;
static PPackage* active_package_prefix = 0;
void lex_in_package_scope(PPackage*pkg)
{
      in_package_scope = pkg;
}

%}

%x CCOMMENT
%x PCOMMENT
%x LCOMMENT
%x LIBMAP
%x CSTRING
%x TRIPLESTRING
%s UDPTABLE
%x PPTIMESCALE_SCALE
%x PPTIMESCALE_UNITS
%x PPTIMESCALE_SLASH
%x PPTIMESCALE_ERROR
%x PPUCDRIVE
%x PPUCDRIVE_ERROR
%x PPDEFAULT_NETTYPE
%x PPDEFAULT_NETTYPE_ERROR
%x PPBEGIN_KEYWORDS
%x PPBEGIN_KEYWORDS_ERROR
%s EDGES
%x REAL_SCALE

W [ \t\b\f\r]+
FW [ \t\f\r\v\n]
FSM "tool"{FW}+("state_vector"|"enum"){FW}+

S [afpnumkKMGT]

TU [munpf]

%%

  /* Recognize the various line directives. */
^"#line"[ \t]+.+ { line_directive(); }
^[ \t]*"`line"[ \t]+.+ { if (line_directive2()) return K_SOURCE_FILE_BOUNDARY; }

[ \t\b\f\r] { ; }
\n { yylloc.first_line += 1; }

  /* C++ style comments start with / / and run to the end of the
     current line. These are very easy to handle. The meta-comments
     format is a little more tricky to handle, but do what we can. */

  /* The lexor detects "// synthesis translate_on/off" meta-comments,
     we handle them here by turning on/off a flag. The pform uses
     that flag to attach implicit attributes to "initial" and
     "always" statements. */

"// Icarus preprocessor had ("[0-9]+") errors."\n { pre_process_failed(yytext); }
"//"{W}*"synthesis"{W}+"translate_on"{W}*\n { pform_mc_translate_on(true); yylloc.first_line += 1; }
"//"{W}*"synthesis"{W}+"translate_off"{W}*\n { pform_mc_translate_on(false); yylloc.first_line += 1; }
"//"{W}*"tool"{W}+("state_vector"|"enum"){W}+[^\n]* {
      pform_record_fsm_pragma(yylloc, yytext + 2);
}
"//" { comment_enter = YY_START; BEGIN(LCOMMENT); }
<LCOMMENT>.    { yymore(); }
<LCOMMENT>\n   { yylloc.first_line += 1; BEGIN(comment_enter); }

<LIBMAP>\"[^\"\n]*\" { libmap_text += yytext; }
<LIBMAP>"//".*  { ; }
<LIBMAP>\n      { yylloc.first_line += 1; libmap_text += ' '; }
<LIBMAP>";"     { BEGIN(0);
		  libmap_statement(libmap_loc, libmap_is_include, libmap_text); }
<LIBMAP>.       { libmap_text += yytext; }
<LIBMAP><<EOF>> { VLerror(libmap_loc, "error: library map statement is "
			  "missing its `;'.");
		  BEGIN(0);
		  yyterminate(); }


  /* The contents of C-style comments are ignored, like white space. */

"/*"{FW}*{FSM} {
      fsm_pragma_comment.assign(yytext + 2, yyleng - 2);
      fsm_pragma_loc = yylloc;
      for (size_t idx = 2; idx < static_cast<size_t>(yyleng); ++idx)
	    if (yytext[idx] == '\n')
		  yylloc.first_line += 1;
      comment_enter = YY_START;
      BEGIN(CCOMMENT);
}
"/*" { comment_enter = YY_START; BEGIN(CCOMMENT); }
<CCOMMENT>.    {
      if (!fsm_pragma_comment.empty())
	    fsm_pragma_comment += *yytext;
}
  /* Check for a possible nested comment. */
<CCOMMENT>"/*" { VLerror(yylloc, "error: Possible nested comment."); }
<CCOMMENT>\n   {
      yylloc.first_line += 1;
      if (!fsm_pragma_comment.empty())
	    fsm_pragma_comment += '\n';
}
<CCOMMENT>"*/" {
      if (!fsm_pragma_comment.empty()) {
	    pform_record_fsm_pragma(fsm_pragma_loc, fsm_pragma_comment);
	    fsm_pragma_comment.clear();
      }
      BEGIN(comment_enter);
}


"(*" { return K_PSTAR; }
"*)" { return K_STARP; }
".*" { return K_DOTSTAR; }
"<<" { return K_LS; }
"<<<" { return K_LS; /* Note: Functionally, <<< is the same as <<. */}
">>"  { return K_RS; }
">>>" { return K_RSS; }
"**" { return K_POW; }
"<=" { return K_LE; }
">=" { return K_GE; }
"=>" { return K_EG; }
"+=>"|"-=>"	{
			/*
			 * Resolve the ambiguity between the += assignment
			 * operator and +=> polarity edge path operator
			 *
			 * +=> should be treated as two separate tokens '+' and
			 * '=>' (K_EG), therefore we only consume the first
			 * character of the matched pattern i.e. either + or -
			 * and push back the rest of the matches text (=>) in
			 * the input stream.
			 */
			const int token_length = (int)yyleng;
			yyless(1);
			if (lexor_column_known)
			      lexor_column -= token_length - 1;
			return yytext[0];
		}
"*>" { return K_SG; }
"==" { return K_EQ; }
"!=" { return K_NE; }
"===" { return K_CEQ; }
"!==" { return K_CNE; }
"==?" { return K_WEQ; }
"!=?" { return K_WNE; }
"||" { return K_LOR; }
"&&" { return K_LAND; }
"<->" { return K_LEQUIV; }
"&&&" { return K_TAND; }
"~|" { return K_NOR; }
"~^" { return K_NXOR; }
"^~" { return K_NXOR; }
"~&" { return K_NAND; }
"->" { return K_TRIGGER; }
"->>" { return K_NB_TRIGGER; }
"|->" { return K_PIPE_IMPL_OV; }
  /* IEEE 1800-2017/2023 16.12.9: the two followed-by operators have
     distinct tokens so their overlap timing is explicit in the grammar. */
"#-#" { return K_FOLLOWED_BY_OV; }
"#=#" { return K_FOLLOWED_BY_NOV; }
  /* M9: SVA consecutive repetition opener. `[*` is not valid in any
     other context (no prefix `*` operator), so lexing it as one token
     lets the parser keep bit/part selects unambiguous. */
"[*" { return K_LBSTAR; }
  /* Distinguish shorthand repetitions from ordinary expression selects.
     Trailing context leaves whitespace and comments for the normal lexer. */
"["/([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)*"+"([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)*"]" { return K_LBPLUS; }
"["/([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)+"*"([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)*"]" { return K_LBSPACESTAR; }
  /* M9-NFA stage C.1: SVA goto `[->' and nonconsecutive `[=' repetition
     openers (16.9.2). Like `[*', these two-/three-character sequences do
     not begin any other construct (an empty `[' is never immediately
     followed by `=' or `->'), so lexing them as single tokens keeps
     bit/part selects unambiguous. */
"[->" { return K_LBGOTO; }
"[=" { return K_LBEQ; }
"|=>" { return K_PIPE_IMPL_NOV; }
"+:" { return K_PO_POS; }
"-:" { return K_PO_NEG; }
"<+" { return K_CONTRIBUTE; }
"+=" { return K_PLUS_EQ; }
"-=" { return K_MINUS_EQ; }
"*=" { return K_MUL_EQ; }
"/=" { return K_DIV_EQ; }
"%=" { return K_MOD_EQ; }
"&=" { return K_AND_EQ; }
"|=" { return K_OR_EQ; }
"^=" { return K_XOR_EQ; }
"<<=" { return K_LS_EQ; }
">>=" { return K_RS_EQ; }
"<<<=" { return K_LS_EQ; }
">>>=" { return K_RSS_EQ; }
"+/-" { return K_PLUS_MINUS; }
"+%-" { return K_PLUS_PERCENT_MINUS; }
"++" { return K_INCR; }
"--" {return K_DECR; }
"'{" { return K_LP; }
"::" { return K_SCOPE_RES; }

  /* In constraints, distinguish implication from the event trigger when
     followed by a braced set or the unbraced foreach constraint form. */
"->"/{W}*"{" { return gn_system_verilog()? K_CONSTRAINT_IMPL :  K_TRIGGER; }
"->"/{W}*"foreach" { return gn_system_verilog()? K_CONSTRAINT_IMPL :  K_TRIGGER; }

  /* Watch out for the tricky case of (*). Cannot parse this as "(*"
     and ")", but since I know that this is really ( * ), replace it
     with "*" and return that. */
"("{W}*"*"{W}*")" { return '*'; }

<EDGES>"]" { BEGIN(0); return yytext[0]; }
[}{;:\[\],()#=.@&!?<>%|^~+*/-] {
      if (yytext[0] == '(') {
	    if (with_clause_depth) with_clause_depth += 1;
	    else if (with_clause_pending) with_clause_depth = 1;
      } else if (yytext[0] == ')' && with_clause_depth) {
	    with_clause_depth -= 1;
      }
      with_clause_pending = false;
      if (yytext[0] == ';' && sva_named_decl_header == 2)
	    sva_named_decl_header = 3;
      else if (yytext[0] == ';' && sva_named_decl_header == 4)
	    sva_named_decl_header = 3;
      else if (sva_named_decl_header == 1 || sva_named_decl_header == 3)
	    sva_named_decl_header = 0;
      return yytext[0];
}

\"\"\"        {
		if (generation_flag < GN_VER2023)
		      VLerror(yylloc, "error: Triple-quoted string literals require IEEE 1800-2023 (-g2023).");
		BEGIN(TRIPLESTRING);
      }
\"            { BEGIN(CSTRING); }
<CSTRING>\\\\ { yymore(); /* Catch \\, which is a \ escaping itself */ }
<CSTRING>\\\" { yymore(); /* Catch \", which is an escaped quote */ }
<CSTRING>\\x[xXzZ] { VLerror(yylloc, "error: x and z are not allowed as hexadecimal digits in string escape."); yymore(); }
<CSTRING>\\\n { yymore(); /* Catch \\n, which will be filtered out */
		yylloc.first_line += 1; }
<CSTRING>\n   { VLerror(yylloc, "error: Unescaped newline in quoted string literal.");
		yymore();
		yylloc.first_line += 1; }
<CSTRING>\"   {
		BEGIN(0);
		yylval.text = yytext_string_filter(yytext, yyleng);
		yylval.text[strlen(yylval.text)-1] = 0;
		return STRING; }
<CSTRING>.    { yymore(); }
<TRIPLESTRING>\\\\ { yymore(); }
<TRIPLESTRING>\\\" { yymore(); }
<TRIPLESTRING>\\\n { yymore(); yylloc.first_line += 1; }
<TRIPLESTRING>\n   { yymore(); yylloc.first_line += 1; }
<TRIPLESTRING>\"\"\" {
		BEGIN(0);
		yylval.text = yytext_string_filter(yytext, yyleng, true);
		yylval.text[strlen(yylval.text)-3] = 0;
		return STRING;
      }
<TRIPLESTRING>.    { yymore(); }

  /* The UDP Table is a unique lexical environment. These are most
     tokens that we can expect in a table. */
<UDPTABLE>\(\?0\)    { return '_'; }
<UDPTABLE>\(\?1\)    { return '+'; }
<UDPTABLE>\(\?[xX]\) { return '%'; }
<UDPTABLE>\(\?\?\)  { return '*'; }
<UDPTABLE>\(01\)    { return 'r'; }
<UDPTABLE>\(0[xX]\) { return 'Q'; }
<UDPTABLE>\(b[xX]\) { return 'q'; }
<UDPTABLE>\(b0\)    { return 'f'; /* b0 is 10|00, but only 10 is meaningful */}
<UDPTABLE>\(b1\)    { return 'r'; /* b1 is 11|01, but only 01 is meaningful */}
<UDPTABLE>\(0\?\)   { return 'P'; }
<UDPTABLE>\(10\)    { return 'f'; }
<UDPTABLE>\(1[xX]\) { return 'M'; }
<UDPTABLE>\(1\?\)   { return 'N'; }
<UDPTABLE>\([xX]0\) { return 'F'; }
<UDPTABLE>\([xX]1\) { return 'R'; }
<UDPTABLE>\([xX]\?\) { return 'B'; }
<UDPTABLE>[bB]     { return 'b'; }
<UDPTABLE>[lL]     { return 'l'; /* IVL extension */ }
<UDPTABLE>[hH]     { return 'h'; /* IVL extension */ }
<UDPTABLE>[fF]     { return 'f'; }
<UDPTABLE>[rR]     { return 'r'; }
<UDPTABLE>[xX]     { return 'x'; }
<UDPTABLE>[nN]     { return 'n'; }
<UDPTABLE>[pP]     { return 'p'; }
<UDPTABLE>[01\?\*\-:;] { return yytext[0]; }

<EDGES>"01" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }
<EDGES>"0x" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }
<EDGES>"0z" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }
<EDGES>"10" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }
<EDGES>"1x" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }
<EDGES>"1z" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }
<EDGES>"x0" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }
<EDGES>"x1" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }
<EDGES>"z0" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }
<EDGES>"z1" { yylval.text = strdupnew(yytext); return K_edge_descriptor; }

  /* `interface class' and an ordinary interface declaration share the
     `interface' keyword, but the grammar reaches them through different
     description paths. Returning the same first token forces Bison to choose
     before it has seen `class' and steals ordinary `interface name' forms.
     Use trailing context (inspected but not consumed) to preserve the source
     spelling while giving the parser an unambiguous first token. Require a
     keyword boundary after `class' so an ordinary interface name such as
     `class_prefixed_if' is not captured. Comments are whitespace for this
     purpose, including comments that span lines. */
"interface"/([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)+"class"([^a-zA-Z0-9$_]) {
      int rc = lexor_keyword_code(yytext, yyleng);
      if (rc == K_interface)
	    return K_interface_class;

      /* In a pre-SystemVerilog keyword set, `interface' remains an ordinary
	 identifier. This rule can still win by longest trailing match. */
      assert(rc == IDENTIFIER);
      assert(yylloc.lexical_pos != UINT_MAX);
      yylloc.lexical_pos += 1;
      yylval.text = strdupnew(yytext);
      return IDENTIFIER;
}

  /* `std::randomize' has existing dedicated grammar for its argument and
     with-clause forms. Keep `std' as an ordinary identifier only for that
     qualified built-in call; all std-qualified type names use the package
     token below and retain package identity for type lookup. */
"std"/([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)*"::"([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)*"randomize"([^a-zA-Z0-9$_]) {
      assert(yylloc.lexical_pos != UINT_MAX);
      yylloc.lexical_pos += 1;
      yylval.text = strdupnew(yytext);
      return IDENTIFIER;
}

  /* `item::' / `item #(' inside a with-clause still name the type. */
"item"/([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)*("::"|"#") {
      item_names_type_here = true;
      REJECT;
}

  /* Preserve an unresolved class name in `function C::new' as an ordinary
     IDENTIFIER. The same first identifier in an untyped ordinary function is
     returned as FUNCTION_IDENTIFIER by the general rule below, avoiding the
     scoped-constructor shift without adding a parser conflict. Trailing
     context is inspected but not consumed, so whitespace/comments and source
     locations continue through their normal rules. */
[a-zA-Z_][a-zA-Z0-9$_]*/([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)*"::" {
      if (in_function_header)
	    scoped_function_header_name = true;
      active_package_prefix = !in_package_scope && gn_system_verilog()
	    ? pform_test_active_package_identifier(yytext) : 0;
      if (active_package_prefix && pform_test_type_identifier(yylloc, yytext))
	    active_package_prefix = 0;
      REJECT;
}

  /* Conversely, an identifier followed by a port list or the old-style
     declaration semicolon is the ordinary function name. */
[a-zA-Z_][a-zA-Z0-9$_]*/([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)*("("|";") {
      if (in_function_header)
	    ordinary_function_header_name = true;
      REJECT;
}

[a-zA-Z_][a-zA-Z0-9$_]* {
      int rc = lexor_keyword_code(yytext, yyleng);
      with_clause_pending = rc == K_with;
      const bool with_iterator_item = with_clause_depth && rc == IDENTIFIER
	    && !item_names_type_here && strcmp(yytext, "item") == 0;
      item_names_type_here = false;
      if (lexor_libmap_mode && (rc == K_library || rc == K_include)) {
	    libmap_is_include = rc == K_include;
	    libmap_text.clear();
	    libmap_loc = yylloc;
	    BEGIN(LIBMAP);
	    break;
      }
      PPackage*active_package = active_package_prefix;
      active_package_prefix = 0;

      if (sva_named_decl_header == 3) {
	    if (rc == K_logic) {
		  rc = K_sva_logic_local;
		  sva_named_decl_header = 4;
	    } else if (rc == K_int) {
		  sva_named_decl_header = 4;
	    } else if (rc == K_bit) {
		  rc = K_sva_bit_local;
		  sva_named_decl_header = 4;
	    } else {
		  sva_named_decl_header = 0;
	    }
      } else if (sva_named_decl_header == 2
		 || sva_named_decl_header == 4) {
	      /* Optional property/sequence formals are part of the header. */
      } else if (rc == K_property || rc == K_sequence) {
	    sva_named_decl_header = 1;
      } else if (sva_named_decl_header == 1 && rc == IDENTIFIER) {
	    sva_named_decl_header = 2;
      } else if (sva_named_decl_header != 0) {
	    sva_named_decl_header = 0;
      }

	/* `bool' is an Icarus extension keyword rather than an IEEE keyword.
	 * A visible user typedef of that name therefore takes precedence, just
	 * as it would if the extension were disabled. Convert it back through
	 * the ordinary identifier path so package/class lookup and lexical
	 * position accounting remain identical to every other typedef name. */
      if (rc == K_bool && gn_system_verilog()) {
	    typedef_t*shadow = in_package_scope
		  ? pform_test_type_identifier(in_package_scope, yytext)
		  : pform_test_type_identifier(yylloc, yytext);
	    if (shadow)
		  rc = IDENTIFIER;
      }

      const bool is_function_header_identifier =
	    in_function_header && rc == IDENTIFIER;
      switch (rc) {
	  case IDENTIFIER:
	    assert(yylloc.lexical_pos != UINT_MAX);
	    yylloc.lexical_pos += 1;
	    yylval.text = strdupnew(yytext);
	    if (strncmp(yylval.text,"PATHPULSE$", 10) == 0)
		  rc = PATHPULSE_IDENTIFIER;
	    break;

	  case K_edge:
	    BEGIN(EDGES);
	    break;

	  case K_module:
	  case K_macromodule:
	    in_module = true;
	    break;

	  case K_endmodule:
	    in_module = false;
	    break;

	  case K_primitive:
	    in_UDP = true;
	    break;

	  case K_endprimitive:
	    in_UDP = false;
	    break;

	  case K_table:
	    BEGIN(UDPTABLE);
	    break;

	  case K_typedef:
	    yylval.flag = false;
	    break;

	  case K_nettype:
	    /* package_item is reused as a compilation-unit description.  Use
	       the existing typedef carrier only at $unit so K_nettype does not
	       grow the long-standing leading-import conflict state. */
	    if (pform_in_compilation_unit_scope()) {
		  yylval.flag = true;
		  rc = K_typedef;
	    } else {
		  yylval.text = 0;
	    }
	    break;

	  case K_localparam:
	    /* In an old-style task/function body, declarations and procedural
	       statements share an ambiguous prefix. Once the parser has selected
	       the statement-list path, preserve localparam as a declaration through
	       a procedural-only token. */
	    if (gn_system_verilog() && pform_in_task_function_scope())
		  rc = K_localparam_statement;
	    break;

	  default:
	    yylval.text = 0;
	    break;
      }

      if (rc == K_function) {
	    in_function_header = true;
	    scoped_function_header_name = false;
	    ordinary_function_header_name = false;
      } else if (in_function_header && rc != IDENTIFIER &&
		 rc != K_automatic && rc != K_static) {
	    /* A keyword return type makes the later name unambiguous. */
	    in_function_header = false;
	    scoped_function_header_name = false;
	    ordinary_function_header_name = false;
      }

	/* Special case: If this is part of a scoped name, then check
	   the package for identifier details. For example, if the
	   source file is  foo::bar, the parse.y will note the
	   PACKAGE_IDENTIFIER and "::" token and mark the
	   "in_package_scope" variable. Then this lexor will see the
	   identifier here and interpret it in the package scope. */
      if (in_package_scope) {
	    if (rc == IDENTIFIER) {
		  if (nettype_t*type = pform_test_nettype_identifier(in_package_scope, yylval.text)) {
			yylval.nettype_identifier.text = yylval.text;
			yylval.nettype_identifier.type = type;
			rc = NETTYPE_IDENTIFIER;
		  } else
		  if (typedef_t*typedef_type = pform_test_type_identifier(in_package_scope, yylval.text)) {
			yylval.type_identifier.text = yylval.text;
			yylval.type_identifier.type = typedef_type;
			rc = TYPE_IDENTIFIER;
		  }
	    }
	    in_package_scope = 0;
	    return rc;
      }

	/* If this identifier names a discipline, then return this as
	   a DISCIPLINE_IDENTIFIER and return the discipline as the
	   value instead. */
      if (rc == IDENTIFIER && gn_verilog_ams_flag) {
	    perm_string tmp = lex_strings.make(yylval.text);
	    map<perm_string,ivl_discipline_t>::iterator cur = disciplines.find(tmp);
	    if (cur != disciplines.end()) {
		  delete[]yylval.text;
		  yylval.discipline = (*cur).second;
		  rc = DISCIPLINE_IDENTIFIER;
	    }
      }

	/* If this identifier names a previously declared package, then
	   return this as a PACKAGE_IDENTIFIER instead. */
      if (rc == IDENTIFIER && gn_system_verilog()) {
	    if (PPackage*pkg = pform_test_package_identifier(yylval.text)) {
		  delete[]yylval.text;
		  yylval.package = pkg;
		  rc = PACKAGE_IDENTIFIER;
	    }
      }

      if (rc == IDENTIFIER && active_package) {
	    delete[]yylval.text;
	    yylval.package = active_package;
	    rc = PACKAGE_IDENTIFIER;
      }

	/* If this identifier names a previously declared type, then
	   return this as a TYPE_IDENTIFIER instead. */
	if (rc == IDENTIFIER && gn_system_verilog()) {
	    if (nettype_t*type = pform_test_nettype_identifier(yylloc, yylval.text)) {
		  yylval.nettype_identifier.text = yylval.text;
		  yylval.nettype_identifier.type = type;
		  rc = NETTYPE_IDENTIFIER;
	    }
	}

      if (rc == IDENTIFIER && gn_system_verilog() && !with_iterator_item) {
	    if (typedef_t*type = pform_test_type_identifier(yylloc, yylval.text)) {
		  yylval.type_identifier.text = yylval.text;
		  yylval.type_identifier.type = type;
		  rc = TYPE_IDENTIFIER;
	    }
      }

      if (is_function_header_identifier) {
	    if (rc == IDENTIFIER && ordinary_function_header_name &&
		!scoped_function_header_name)
		  rc = FUNCTION_IDENTIFIER;
	    in_function_header = false;
	    scoped_function_header_name = false;
	    ordinary_function_header_name = false;
      }

      return rc;
  }


  /* An escaped identifier needs whitespace to terminate before ::. */
\\[^ \t\b\f\r\n]+/[ \t\b\f\r\n]([ \t\b\f\r\n]|[/][*]([^*]|[*]+[^*/])*[*]+[/]|[/][/][^\n]*\n)*"::" {
      active_package_prefix = !in_package_scope && gn_system_verilog()
	    ? pform_test_active_package_identifier(yytext+1) : 0;
      if (active_package_prefix && pform_test_type_identifier(yylloc, yytext+1))
	    active_package_prefix = 0;
      REJECT;
}

\\[^ \t\b\f\r\n]+         {
      PPackage*active_package = active_package_prefix;
      active_package_prefix = 0;
      assert(yylloc.lexical_pos != UINT_MAX);
      yylloc.lexical_pos += 1;
      yylval.text = strdupnew(yytext+1);
      in_function_header = false;
      scoped_function_header_name = false;
      ordinary_function_header_name = false;
      sva_named_decl_header = 0;
      if (active_package) {
	    delete[]yylval.text;
	    yylval.package = active_package;
	    return PACKAGE_IDENTIFIER;
      }
      if (gn_system_verilog()) {
	    if (PPackage*pkg = pform_test_package_identifier(yylval.text)) {
		  delete[]yylval.text;
		  yylval.package = pkg;
		  return PACKAGE_IDENTIFIER;
	    }
      }
      if (gn_system_verilog()) {
	    if (nettype_t*type = pform_test_nettype_identifier(yylloc, yylval.text)) {
		  yylval.nettype_identifier.text = yylval.text;
		  yylval.nettype_identifier.type = type;
		  return NETTYPE_IDENTIFIER;
	    }
      }
      if (gn_system_verilog()) {
	    if (typedef_t*type = pform_test_type_identifier(yylloc, yylval.text)) {
		  yylval.type_identifier.text = yylval.text;
		  yylval.type_identifier.type = type;
		  return TYPE_IDENTIFIER;
	    }
      }
      return IDENTIFIER;
  }

\$([a-zA-Z0-9$_]+)        {
	/* The 1364-1995 timing checks. */
      if (strcmp(yytext,"$hold") == 0)
	    return K_Shold;
      if (strcmp(yytext,"$nochange") == 0)
	    return K_Snochange;
      if (strcmp(yytext,"$period") == 0)
	    return K_Speriod;
      if (strcmp(yytext,"$recovery") == 0)
	    return K_Srecovery;
      if (strcmp(yytext,"$setup") == 0)
	    return K_Ssetup;
      if (strcmp(yytext,"$setuphold") == 0)
	    return K_Ssetuphold;
      if (strcmp(yytext,"$skew") == 0)
	    return K_Sskew;
      if (strcmp(yytext,"$width") == 0)
	    return K_Swidth;
	/* The new 1364-2001 timing checks. */
      if (strcmp(yytext,"$fullskew") == 0)
	    return K_Sfullskew;
      if (strcmp(yytext,"$recrem") == 0)
	    return K_Srecrem;
      if (strcmp(yytext,"$removal") == 0)
	    return K_Sremoval;
      if (strcmp(yytext,"$timeskew") == 0)
	    return K_Stimeskew;

      if (strcmp(yytext,"$attribute") == 0)
	    return KK_attribute;

	/* Keep the one system task with special $root/$unit argument forms
	   separate from general system-function expression parsing. */
      if (strcmp(yytext,"$printtimescale") == 0)
	    return PRINTTIMESCALE;

      if (gn_system_verilog() && strcmp(yytext,"$unit") == 0) {
	    yylval.package = pform_units.back();
	    return PACKAGE_IDENTIFIER;
      }

      yylval.text = strdupnew(yytext);
      return SYSTEM_IDENTIFIER; }


\'[sS]?[dD][ \t]*[0-9][0-9_]* {
      yylval.number = make_unsized_dec(yytext);
      return BASED_NUMBER;
}
\'[sS]?[dD][ \t]*[xzXZ?]_* {
      yylval.number = make_undef_highz_dec(yytext);
      return BASED_NUMBER;
}
\'[sS]?[bB][ \t]*[0-1xzXZ?][0-1xzXZ?_]* {
      yylval.number = make_unsized_binary(yytext);
      return BASED_NUMBER;
}
\'[sS]?[oO][ \t]*[0-7xzXZ?][0-7xzXZ?_]* {
      yylval.number = make_unsized_octal(yytext);
      return BASED_NUMBER;
}
\'[sS]?[hH][ \t]*[0-9a-fA-FxzXZ?][0-9a-fA-FxzXZ?_]* {
      yylval.number = make_unsized_hex(yytext);
      return BASED_NUMBER;
}
\'[01xzXZ] {
      if (!gn_system_verilog()) {
	    VLwarn(yylloc, "warning: Using SystemVerilog 'N bit vector. "
                           "Use at least -g2005-sv to remove this warning.");
      }
      generation_t generation_save = generation_flag;
      generation_flag = GN_VER2005_SV;
      yylval.number = make_unsized_binary(yytext);
      generation_flag = generation_save;
      return UNBASED_NUMBER; }

  /* Decimal numbers are the usual. But watch out for the UDPTABLE
     mode, where there are no decimal numbers. Reject the match if we
     are in the UDPTABLE state. */
[0-9][0-9_]* {
      if (YY_START==UDPTABLE) {
	    REJECT;
      } else {
	    yylval.number = make_unsized_dec(yytext);
	    based_size = yylval.number->as_ulong();
	    return DEC_NUMBER;
      }
}

  /* IEEE 1800-2017 14.11: `##` introduces a cycle delay. Adjacent
     `##` had no legal meaning before this rule (two '#' tokens never
     parse), so reserving it for SystemVerilog changes no legacy
     behavior. */
"##" {
      if (gn_system_verilog()) {
	    return K_CYCLE_DELAY;
      } else REJECT; }

  /* IEEE 1800-2017 5.8: `1step` is a special delay value (clocking
     skews, cycle delays). It cannot collide with identifiers (which
     may not start with a digit) or plain numbers (longest match wins),
     and `1step` was already a lexical error before this rule. */
1step {
      if (gn_system_verilog()) {
	    return K_1step;
      } else REJECT; }

  /* This rule handles scaled time values for SystemVerilog.
     Strip underscore separators (IEEE 1800-2012 §5.7.1) so atof() works. */
[0-9][0-9_]*(\.[0-9][0-9_]*)?{TU}?s {
      if (gn_system_verilog()) {
	    char *tmp = strdupnew(yytext);
	    char *r = tmp, *w = tmp;
	    while (*r) { if (*r != '_') *w++ = *r; r++; }
	    *w = '\0';
	    yylval.text = tmp;
	    return TIME_LITERAL;
      } else REJECT; }

  /* These rules handle the scaled real literals from Verilog-AMS. The
     value is a number with a single letter scale factor. If
     verilog-ams is not enabled, then reject this rule. If it is
     enabled, then collect the scale and use it to scale the value. */
[0-9][0-9_]*\.[0-9][0-9_]*/{S} {
      if (!gn_verilog_ams_flag) REJECT;
      BEGIN(REAL_SCALE);
      yymore();  }

[0-9][0-9_]*/{S} {
      if (!gn_verilog_ams_flag) REJECT;
      BEGIN(REAL_SCALE);
      yymore();  }

<REAL_SCALE>{S} {
      size_t token_len = strlen(yytext);
      char*tmp = new char[token_len + 5];
      int scale = 0;
      strcpy(tmp, yytext);
      switch (tmp[token_len-1]) {
	  case 'a': scale = -18; break; /* atto- */
	  case 'f': scale = -15; break; /* femto- */
	  case 'p': scale = -12; break; /* pico- */
	  case 'n': scale = -9;  break; /* nano- */
	  case 'u': scale = -6;  break; /* micro- */
	  case 'm': scale = -3;  break; /* milli- */
	  case 'k': scale = 3;  break; /* kilo- */
	  case 'K': scale = 3;  break; /* kilo- */
	  case 'M': scale = 6;  break; /* mega- */
	  case 'G': scale = 9;  break; /* giga- */
	  case 'T': scale = 12; break; /* tera- */
	  default: assert(0); break;
      }
      snprintf(tmp+token_len-1, 5, "e%d", scale);
      yylval.realtime = new verireal(tmp);
      delete[]tmp;

      BEGIN(0);
      return REALTIME;  }

[0-9][0-9_]*\.[0-9][0-9_]*([Ee][+-]?[0-9][0-9_]*)? {
      yylval.realtime = new verireal(yytext);
      return REALTIME; }

[0-9][0-9_]*[Ee][+-]?[0-9][0-9_]* {
      yylval.realtime = new verireal(yytext);
      return REALTIME; }


  /* Notice and handle the `timescale directive. */

`timescale { ts_state = 0; BEGIN(PPTIMESCALE_SCALE); }

<PPTIMESCALE_SCALE>10?0? {
      ts_scale = get_timescale_scale(yytext);
      BEGIN(PPTIMESCALE_UNITS); }

<PPTIMESCALE_SCALE>"//" { comment_enter = PPTIMESCALE_SCALE; BEGIN(LCOMMENT); }
<PPTIMESCALE_SCALE>"/*" { comment_enter = PPTIMESCALE_SCALE; BEGIN(CCOMMENT); }
<PPTIMESCALE_SCALE>"\n" { yylloc.first_line += 1; }
<PPTIMESCALE_SCALE>{W}  { ; }
<PPTIMESCALE_SCALE>.    { BEGIN(PPTIMESCALE_ERROR); }

<PPTIMESCALE_UNITS>[munpf]?s {
      if (++ts_state == 1) {
            ts_unit = get_timescale_const(ts_scale, yytext);
            BEGIN(PPTIMESCALE_SLASH);
      } else {
            ts_prec = get_timescale_const(ts_scale, yytext);
            if (in_module) {
                  VLerror(yylloc, "error: timescale directive cannot be inside "
                          "a module definition.");
            }
            if (ts_unit < ts_prec) {
                  VLerror(yylloc, "error: timescale unit must not be less than "
                          "the precision.");
            } else {
                  pform_set_timescale(ts_unit, ts_prec, yylloc.text, yylloc.first_line);
            }
            BEGIN(0);
      } }

<PPTIMESCALE_UNITS>"//" { comment_enter = PPTIMESCALE_UNITS; BEGIN(LCOMMENT); }
<PPTIMESCALE_UNITS>"/*" { comment_enter = PPTIMESCALE_UNITS; BEGIN(CCOMMENT); }
<PPTIMESCALE_UNITS>"\n" { yylloc.first_line += 1; }
<PPTIMESCALE_UNITS>{W}  { ; }
<PPTIMESCALE_UNITS>.    { BEGIN(PPTIMESCALE_ERROR); }

<PPTIMESCALE_SLASH>"/"  { BEGIN(PPTIMESCALE_SCALE); }

<PPTIMESCALE_SLASH>"//" { comment_enter = PPTIMESCALE_SLASH; BEGIN(LCOMMENT); }
<PPTIMESCALE_SLASH>"/*" { comment_enter = PPTIMESCALE_SLASH; BEGIN(CCOMMENT); }
<PPTIMESCALE_SLASH>"\n" { yylloc.first_line += 1; }
<PPTIMESCALE_SLASH>{W}  { ; }
<PPTIMESCALE_SLASH>.    { BEGIN(PPTIMESCALE_ERROR); }

  /* On error, try to recover by skipping to the end of the line. */
<PPTIMESCALE_ERROR>[^\n]+ {
      VLerror(yylloc, "error: Invalid `timescale directive.");
      BEGIN(0); }

  /* Notice and handle the `celldefine and `endcelldefine directives. */

`celldefine    { in_celldefine = true; }
`endcelldefine { in_celldefine = false; }

  /* Notice and handle the `resetall directive. */

`resetall {
      if (in_module) {
	    VLerror(yylloc, "error: `resetall directive cannot be inside a "
		    "module definition.");
      } else if (in_UDP) {
	    VLerror(yylloc, "error: `resetall directive cannot be inside a "
		    "UDP definition.");
      } else {
	    reset_all();
      } }

  /* Notice and handle the `unconnected_drive directive. */

`unconnected_drive { BEGIN(PPUCDRIVE); }

<PPUCDRIVE>[a-zA-Z0-9_]+ {
      process_ucdrive(yytext);
      if (in_module) {
	    VLerror(yylloc, "error: `unconnected_drive directive cannot be "
		    "inside a module definition.");
      }
      BEGIN(0); }

<PPUCDRIVE>"//" { comment_enter = PPUCDRIVE; BEGIN(LCOMMENT); }
<PPUCDRIVE>"/*" { comment_enter = PPUCDRIVE; BEGIN(CCOMMENT); }
<PPUCDRIVE>"\n" { yylloc.first_line += 1; }
<PPUCDRIVE>{W}  { ; }
<PPUCDRIVE>.    { BEGIN(PPUCDRIVE_ERROR); }

  /* On error, try to recover by skipping to the end of the line. */
<PPUCDRIVE_ERROR>[^\n]+ {
      VLerror(yylloc, "error: Invalid `unconnected_drive directive.");
      BEGIN(0); }

  /* Notice and handle the `nounconnected_drive directive. */

`nounconnected_drive {
      if (in_module) {
	    VLerror(yylloc, "error: `nounconnected_drive directive cannot be "
                    "inside a module definition.");
      }
      uc_drive = UCD_NONE; }

  /* These are directives that I do not yet support. I think that IVL
     should handle these, not an external preprocessor. */
  /* From 1364-2005 Chapter 19. */
^{W}?`pragma{W}?.*                  {  }

  /* From 1364-2005 Annex D. */
^{W}?`default_decay_time{W}?.* {
      VLwarn(yylloc, "warning: `default_decay_time is unsupported and ignored.");
}
^{W}?`default_trireg_strength{W}?.* {
      VLwarn(yylloc, "warning: `default_trireg_strength is unsupported and ignored.");
}
^{W}?`delay_mode_distributed{W}?.*  {  }
^{W}?`delay_mode_path{W}?.*         {  }
^{W}?`delay_mode_unit{W}?.*         {  }
^{W}?`delay_mode_zero{W}?.*         {  }

  /* From other places. */
^{W}?`disable_portfaults{W}?.*      {  }
^{W}?`enable_portfaults{W}?.*       {  }
`endprotect                         {  }
^{W}?`nosuppress_faults{W}?.*       {  }
`protect                            {  }
^{W}?`suppress_faults{W}?.*         {  }
^{W}?`uselib{W}?.*                  {  }

  /* Notice and handle the `begin_keywords directive. */

`begin_keywords { BEGIN(PPBEGIN_KEYWORDS); }

<PPBEGIN_KEYWORDS>\"[a-zA-Z0-9 -\.]*\" {
      int previous_keyword_mask = lexor_keyword_mask;
      bool recognized = true;

      char*word = yytext+1;
      char*tail = strchr(word, '"');
      tail[0] = 0;
      if (strcmp(word,"1364-1995") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995;
      } else if (strcmp(word,"1364-2001") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995
		                |GN_KEYWORDS_1364_2001
		                |GN_KEYWORDS_1364_2001_CONFIG;
      } else if (strcmp(word,"1364-2001-noconfig") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995
		                |GN_KEYWORDS_1364_2001;
      } else if (strcmp(word,"1364-2005") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995
		                |GN_KEYWORDS_1364_2001
		                |GN_KEYWORDS_1364_2001_CONFIG
		                |GN_KEYWORDS_1364_2005;
      } else if (strcmp(word,"1800-2005") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995
		                |GN_KEYWORDS_1364_2001
		                |GN_KEYWORDS_1364_2001_CONFIG
		                |GN_KEYWORDS_1364_2005
		                |GN_KEYWORDS_1800_2005;
      } else if (strcmp(word,"1800-2009") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995
		                |GN_KEYWORDS_1364_2001
		                |GN_KEYWORDS_1364_2001_CONFIG
		                |GN_KEYWORDS_1364_2005
		                |GN_KEYWORDS_1800_2005
		                |GN_KEYWORDS_1800_2009;
      } else if (strcmp(word,"1800-2012") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995
		                |GN_KEYWORDS_1364_2001
		                |GN_KEYWORDS_1364_2001_CONFIG
		                |GN_KEYWORDS_1364_2005
		                |GN_KEYWORDS_1800_2005
		                |GN_KEYWORDS_1800_2009
		                |GN_KEYWORDS_1800_2012;
	  } else if (strcmp(word,"1800-2017") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995
				        |GN_KEYWORDS_1364_2001
				        |GN_KEYWORDS_1364_2001_CONFIG
				        |GN_KEYWORDS_1364_2005
				        |GN_KEYWORDS_1800_2005
				        |GN_KEYWORDS_1800_2009
				        |GN_KEYWORDS_1800_2012
				        |GN_KEYWORDS_1800_2017;
	  } else if (strcmp(word,"1800-2023") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995
				        |GN_KEYWORDS_1364_2001
				        |GN_KEYWORDS_1364_2001_CONFIG
				        |GN_KEYWORDS_1364_2005
				        |GN_KEYWORDS_1800_2005
				        |GN_KEYWORDS_1800_2009
				        |GN_KEYWORDS_1800_2012
				        |GN_KEYWORDS_1800_2017
				        |GN_KEYWORDS_1800_2023;
      } else if (strcmp(word,"VAMS-2.3") == 0) {
	    lexor_keyword_mask = GN_KEYWORDS_1364_1995
		                |GN_KEYWORDS_1364_2001
		                |GN_KEYWORDS_1364_2001_CONFIG
		                |GN_KEYWORDS_1364_2005
		                |GN_KEYWORDS_VAMS_2_3;
      } else {
	VLerror(yylloc, "error: Unrecognized `begin_keywords version specifier: %s",
		word);
	lexor_keyword_mask = previous_keyword_mask;
	recognized = false;
      }
      if (recognized)
	    keyword_mask_stack.push_front(previous_keyword_mask);
      BEGIN(0);
 }

<PPBEGIN_KEYWORDS>"//" { comment_enter = PPBEGIN_KEYWORDS; BEGIN(LCOMMENT); }
<PPBEGIN_KEYWORDS>"/*" { comment_enter = PPBEGIN_KEYWORDS; BEGIN(CCOMMENT); }
<PPBEGIN_KEYWORDS>"\n" { yylloc.first_line += 1; }
<PPBEGIN_KEYWORDS>{W}  { ; }
<PPBEGIN_KEYWORDS>.    { BEGIN(PPBEGIN_KEYWORDS_ERROR); }

  /* On error, try to recover by skipping to the end of the line. */
<PPBEGIN_KEYWORDS_ERROR>[^\n]+ {
      VLerror(yylloc, "error: Invalid `begin_keywords directive.");
      BEGIN(0); }

  /* Notice and handle the `end_keywords directive. */

`end_keywords {
      if (!keyword_mask_stack.empty()) {
	    lexor_keyword_mask = keyword_mask_stack.front();
	    keyword_mask_stack.pop_front();
      } else {
	    VLwarn(yylloc, "warning: Mismatched `end_keywords directive");
      }
 }

  /* IEEE 1800-2023 requires each begin_keywords directive to be paired
     with an end_keywords directive. Earlier editions permit an unmatched
     begin_keywords, so only diagnose this at EOF in 2023 mode. */
<INITIAL><<EOF>> {
      if (generation_flag >= GN_VER2023 && !keyword_mask_stack.empty())
	    VLerror(yylloc, "error: Unmatched `begin_keywords directive.");
      yyterminate();
 }

  /* Notice and handle the `default_nettype directive. */

`default_nettype { BEGIN(PPDEFAULT_NETTYPE); }

<PPDEFAULT_NETTYPE>[a-zA-Z0-9_]+ {
      NetNet::Type net_type;
  /* Add support for other wire types and better error detection. */
      if (strcmp(yytext,"wire") == 0) {
	    net_type = NetNet::WIRE;

      } else if (strcmp(yytext,"tri") == 0) {
	    net_type = NetNet::TRI;

      } else if (strcmp(yytext,"tri0") == 0) {
	    net_type = NetNet::TRI0;

      } else if (strcmp(yytext,"tri1") == 0) {
	    net_type = NetNet::TRI1;

      } else if (strcmp(yytext,"wand") == 0) {
	    net_type = NetNet::WAND;

      } else if (strcmp(yytext,"triand") == 0) {
	    net_type = NetNet::TRIAND;

      } else if (strcmp(yytext,"wor") == 0) {
	    net_type = NetNet::WOR;

      } else if (strcmp(yytext,"trior") == 0) {
	    net_type = NetNet::TRIOR;

      } else if (strcmp(yytext,"trireg") == 0) {
	    net_type = NetNet::TRIREG;

      } else if (strcmp(yytext,"uwire") == 0) {
	    net_type = NetNet::UNRESOLVED_WIRE;

      } else if (strcmp(yytext,"none") == 0) {
	    net_type = NetNet::NONE;

      } else {
	    VLerror(yylloc, "error: Net type '%s' is not a valid (or supported) "
		            "default net type.", yytext);
	    net_type = NetNet::WIRE;
	    error_count += 1;
      }
      pform_set_default_nettype(net_type, yylloc.text, yylloc.first_line);
      BEGIN(0);
  }

<PPDEFAULT_NETTYPE>"//" { comment_enter = PPDEFAULT_NETTYPE; BEGIN(LCOMMENT); }
<PPDEFAULT_NETTYPE>"/*" { comment_enter = PPDEFAULT_NETTYPE; BEGIN(CCOMMENT); }
<PPDEFAULT_NETTYPE>"\n" { yylloc.first_line += 1; }
<PPDEFAULT_NETTYPE>{W}  { ; }
<PPDEFAULT_NETTYPE>.    { BEGIN(PPDEFAULT_NETTYPE_ERROR); }

  /* On error, try to recover by skipping to the end of the line. */
<PPDEFAULT_NETTYPE_ERROR>[^\n]+ {
      VLerror(yylloc, "error: Invalid `default_nettype directive.");
      BEGIN(0); }

  /* These are directives that are not supported by me and should have
     been handled by an external preprocessor such as ivlpp. */

^{W}?`define{W}?.* {
      VLwarn(yylloc, "warning: `define not supported. Use an external preprocessor.");
  }

^{W}?`else{W}?.* {
      VLwarn(yylloc, "warning: `else not supported. Use an external preprocessor.");
  }

^{W}?`elsif{W}?.* {
      VLwarn(yylloc, "warning: `elsif not supported. Use an external preprocessor.");
  }

^{W}?`endif{W}?.* {
      VLwarn(yylloc, "warning: `endif not supported. Use an external preprocessor.");
  }

^{W}?`ifdef{W}?.* {
      VLwarn(yylloc, "warning: `ifdef not supported. Use an external preprocessor.");
  }

^{W}?`ifndef{W}?.* {
      VLwarn(yylloc, "warning: `ifndef not supported. Use an external preprocessor.");
  }

^`include{W}?.* {
      VLwarn(yylloc, "warning: `include not supported. Use an external preprocessor.");
  }

^`undef{W}?.* {
      VLwarn(yylloc, "warning: `undef not supported. Use an external preprocessor.");
  }

`[a-zA-Z_]+ {
      VLwarn(yylloc, "warning: Macro replacement not supported. "
             "Use an external preprocessor.");
  }


`{W} { VLerror(yylloc, "error: Stray tic (`) here. Perhaps you put white "
                       "space between the tic and preprocessor directive?"); }

. { return yytext[0]; }

  /* Final catchall. something got lost or mishandled. */
  /* XXX Should we tell the user something about the lexical state? */

<*>.|\n {
      if (isprint(yytext[0]))
            VLerror(yylloc, "error: Unmatched character (%c).", yytext[0]);
      else
            VLerror(yylloc, "error: Unmatched character (0x%x).",
			    (unsigned char) yytext[0]);
}

%%

/*
 * The UDP state table needs some slightly different treatment by the
 * lexor. The level characters are normally accepted as other things,
 * so the parser needs to switch my mode when it believes in needs to.
 */
void lex_end_table()
{
      BEGIN(INITIAL);
}

static unsigned truncate_to_integer_width(const verinum::V*bits, unsigned size)
{
      if (size <= integer_width) return size;

      verinum::V pad = bits[size-1];
      if (pad == verinum::V1) pad = verinum::V0;

      for (unsigned idx = integer_width; idx < size; idx += 1) {
	    if (bits[idx] != pad) {
		  VLwarn(yylloc, "warning: Unsized numeric constant truncated "
                                 "to integer width.");
		  break;
	    }
      }
      return integer_width;
}

verinum*make_unsized_binary(const char*txt)
{
      bool sign_flag = false;
      bool single_flag = false;
      const char*ptr = txt;
      assert(*ptr == '\'');
      ptr += 1;

      if (tolower(*ptr) == 's') {
	    sign_flag = true;
	    ptr += 1;
      }

      assert((tolower(*ptr) == 'b') || gn_system_verilog());
      if (tolower(*ptr) == 'b') {
	    ptr += 1;
      } else {
	    assert(sign_flag == false);
	    single_flag = true;
      }

      while (*ptr && ((*ptr == ' ') || (*ptr == '\t')))
	    ptr += 1;

      unsigned size = 0;
      for (const char*idx = ptr ;  *idx ;  idx += 1)
	    if (*idx != '_') size += 1;

      if (size == 0) {
	    VLerror(yylloc, "error: Numeric literal has no digits in it.");
	    verinum*out = new verinum();
	    out->has_sign(sign_flag);
	    out->is_single(single_flag);
	    return out;
      }

      if ((based_size > 0) && (size > based_size)) VLwarn(yylloc,
          "warning: Extra digits given for sized binary constant.");

	// Allocate one extra bit in case we need to zero-extend.
      verinum::V*bits = new verinum::V[size+1];

      unsigned idx = size;
      while (*ptr) {
	    switch (ptr[0]) {
		case '0':
		  bits[--idx] = verinum::V0;
		  break;
		case '1':
		  bits[--idx] = verinum::V1;
		  break;
		case 'z': case 'Z': case '?':
		  bits[--idx] = verinum::Vz;
		  break;
		case 'x': case 'X':
		  bits[--idx] = verinum::Vx;
		  break;
		  case '_':
		  break;
		default:
		  fprintf(stderr, "%c\n", ptr[0]);
		  assert(0);
	    }
	    ptr += 1;
      }

      if (gn_strict_expr_width_flag && (based_size == 0))
	    size = truncate_to_integer_width(bits, size);

      if (sign_flag && (size < integer_width) && (bits[size-1] == verinum::V1))
	    bits[size++] = verinum::V0;

      verinum*out = new verinum(bits, size, false);
      out->has_sign(sign_flag);
      out->is_single(single_flag);
      delete[]bits;
      return out;
}


verinum*make_unsized_octal(const char*txt)
{
      bool sign_flag = false;
      const char*ptr = txt;
      assert(*ptr == '\'');
      ptr += 1;

      if (tolower(*ptr) == 's') {
	    sign_flag = true;
	    ptr += 1;
      }

      assert(tolower(*ptr) == 'o');
      ptr += 1;

      while (*ptr && ((*ptr == ' ') || (*ptr == '\t')))
	    ptr += 1;

      unsigned size = 0;
      for (const char*idx = ptr ;  *idx ;  idx += 1)
	    if (*idx != '_') size += 3;

      if (based_size > 0) {
            int rem = based_size % 3;
	    if (rem != 0) based_size += 3 - rem;
	    if (size > based_size) VLwarn(yylloc,
	        "warning: Extra digits given for sized octal constant.");
      }

	// Allocate one extra bit in case we need to zero-extend.
      verinum::V*bits = new verinum::V[size+1];

      unsigned idx = size;
      while (*ptr) {
	    unsigned val;
	    switch (ptr[0]) {
		case '0': case '1': case '2': case '3':
		case '4': case '5': case '6': case '7':
		  val = *ptr - '0';
		  bits[--idx] = (val&4) ? verinum::V1 : verinum::V0;
		  bits[--idx] = (val&2) ? verinum::V1 : verinum::V0;
		  bits[--idx] = (val&1) ? verinum::V1 : verinum::V0;
		  break;
		case 'x': case 'X':
		  bits[--idx] = verinum::Vx;
		  bits[--idx] = verinum::Vx;
		  bits[--idx] = verinum::Vx;
		  break;
		case 'z': case 'Z': case '?':
		  bits[--idx] = verinum::Vz;
		  bits[--idx] = verinum::Vz;
		  bits[--idx] = verinum::Vz;
		  break;
		case '_':
		  break;
		default:
		  assert(0);
	    }
	    ptr += 1;
      }

      if (gn_strict_expr_width_flag && (based_size == 0))
	    size = truncate_to_integer_width(bits, size);

      if (sign_flag && (size < integer_width) && (bits[size-1] == verinum::V1))
	    bits[size++] = verinum::V0;

      verinum*out = new verinum(bits, size, false);
      out->has_sign(sign_flag);
      delete[]bits;
      return out;
}


verinum*make_unsized_hex(const char*txt)
{
      bool sign_flag = false;
      const char*ptr = txt;
      assert(*ptr == '\'');
      ptr += 1;

      if (tolower(*ptr) == 's') {
	    sign_flag = true;
	    ptr += 1;
      }
      assert(tolower(*ptr) == 'h');

      ptr += 1;
      while (*ptr && ((*ptr == ' ') || (*ptr == '\t')))
	    ptr += 1;

      unsigned size = 0;
      for (const char*idx = ptr ;  *idx ;  idx += 1)
	    if (*idx != '_') size += 4;

      if (based_size > 0) {
            int rem = based_size % 4;
	    if (rem != 0) based_size += 4 - rem;
	    if (size > based_size) VLwarn(yylloc,
	        "warning: Extra digits given for sized hex constant.");
      }

	// Allocate one extra bit in case we need to zero-extend.
      verinum::V*bits = new verinum::V[size+1];

      unsigned idx = size;
      while (*ptr) {
	    unsigned val;
	    switch (ptr[0]) {
		case '0': case '1': case '2': case '3': case '4':
		case '5': case '6': case '7': case '8': case '9':
		  val = *ptr - '0';
		  bits[--idx] = (val&8) ? verinum::V1 : verinum::V0;
		  bits[--idx] = (val&4) ? verinum::V1 : verinum::V0;
		  bits[--idx] = (val&2) ? verinum::V1 : verinum::V0;
		  bits[--idx] = (val&1) ? verinum::V1 : verinum::V0;
		  break;
		case 'a': case 'b': case 'c': case 'd': case 'e': case 'f':
		case 'A': case 'B': case 'C': case 'D': case 'E': case 'F':
		  val = tolower(*ptr) - 'a' + 10;
		  bits[--idx] = (val&8) ? verinum::V1 : verinum::V0;
		  bits[--idx] = (val&4) ? verinum::V1 : verinum::V0;
		  bits[--idx] = (val&2) ? verinum::V1 : verinum::V0;
		  bits[--idx] = (val&1) ? verinum::V1 : verinum::V0;
		  break;
		case 'x': case 'X':
		  bits[--idx] = verinum::Vx;
		  bits[--idx] = verinum::Vx;
		  bits[--idx] = verinum::Vx;
		  bits[--idx] = verinum::Vx;
		  break;
		case 'z': case 'Z': case '?':
		  bits[--idx] = verinum::Vz;
		  bits[--idx] = verinum::Vz;
		  bits[--idx] = verinum::Vz;
		  bits[--idx] = verinum::Vz;
		  break;
		case '_':
		  break;
		default:
		  assert(0);
	    }
	    ptr += 1;
      }

      if (gn_strict_expr_width_flag && (based_size == 0))
	    size = truncate_to_integer_width(bits, size);

      if (sign_flag && (size < integer_width) && (bits[size-1] == verinum::V1))
	    bits[size++] = verinum::V0;

      verinum*out = new verinum(bits, size, false);
      out->has_sign(sign_flag);
      delete[]bits;
      return out;
}


/* Divide the integer given by the string by 2. Return the remainder bit. */
static int dec_buf_div2(char *buf)
{
    int partial;
    int len = strlen(buf);
    char *dst_ptr;
    int pos;

    partial = 0;
    pos = 0;

    /* dst_ptr overwrites buf, but all characters that are overwritten
       were already used by the reader. */
    dst_ptr = buf;

    while(buf[pos] == '0')
	++pos;

    for(; pos<len; ++pos){
	if (buf[pos]=='_')
	    continue;

	assert(isdigit(buf[pos]));

	partial= partial*10 + (buf[pos]-'0');

	if (partial >= 2){
	    *dst_ptr = partial/2 + '0';
	    partial = partial & 1;

	    ++dst_ptr;
	}
	else{
	    *dst_ptr = '0';
	    ++dst_ptr;
	}
    }

    // If result of division was zero string, it should remain that way.
    // Don't eat the last zero...
    if (dst_ptr == buf){
	*dst_ptr = '0';
	++dst_ptr;
    }
    *dst_ptr = 0;

    return partial;
}

/* Support a single x, z or ? as a decimal constant (from 1364-2005). */
verinum* make_undef_highz_dec(const char* ptr)
{
      bool signed_flag = false;

      assert(*ptr == '\'');
      /* The number may have decorations of the form 'sd<code>,
         possibly with space between the d and the <code>.
         Also, the 's' is optional, and marks the number as signed. */
      ptr += 1;

      if (tolower(*ptr) == 's') {
	  signed_flag = true;
	  ptr += 1;
      }

      assert(tolower(*ptr) == 'd');
      ptr += 1;

      while (*ptr && ((*ptr == ' ') || (*ptr == '\t')))
	  ptr += 1;

	/* Process the code. */
      verinum::V* bits = new verinum::V[1];
      switch (*ptr) {
	  case 'x':
	  case 'X':
	    bits[0] = verinum::Vx;
	    break;
	  case 'z':
	  case 'Z':
	  case '?':
	    bits[0] = verinum::Vz;
	    break;
	  default:
	    assert(0);
      }
      ptr += 1;
      while (*ptr == '_') ptr += 1;
      assert(*ptr == 0);

      verinum*out = new verinum(bits, 1, false);
      out->has_sign(signed_flag);
      delete[]bits;
      return out;
}

/*
 * Making a decimal number is much easier than the other base numbers
 * because there are no z or x values to worry about. It is much
 * harder than other base numbers because the width needed in bits is
 * hard to calculate.
 */

verinum*make_unsized_dec(const char*ptr)
{
      char buf[4096];
      bool signed_flag = false;
      unsigned idx;

      if (ptr[0] == '\'') {
	      /* The number has decorations of the form 'sd<digits>,
		 possibly with space between the d and the <digits>.
		 Also, the 's' is optional, and marks the number as
		 signed. */
	    ptr += 1;

	    if (tolower(*ptr) == 's') {
		  signed_flag = true;
		  ptr += 1;
	    }

	    assert(tolower(*ptr) == 'd');
	    ptr += 1;

	    while (*ptr && ((*ptr == ' ') || (*ptr == '\t')))
		  ptr += 1;

      } else {
	      /* ... or an undecorated decimal number is passed
		 it. These numbers are treated as signed decimal. */
	    assert(isdigit(*ptr));
	    signed_flag = true;
      }


	/* Copy the digits into a buffer that I can use to do in-place
	   decimal divides. */
      idx = 0;
      while ((idx < sizeof buf) && (*ptr != 0)) {
	    if (*ptr == '_') {
		  ptr += 1;
		  continue;
	    }

	    buf[idx++] = *ptr++;
      }

      if (idx == sizeof buf) {
	    fprintf(stderr, "Ridiculously long"
		    " decimal constant will be truncated!\n");
	    idx -= 1;
      }

      buf[idx] = 0;
      unsigned tmp_size = idx * 4 + 1;
      verinum::V *bits = new verinum::V[tmp_size];

      idx = 0;
      while (idx < tmp_size) {
	    int rem = dec_buf_div2(buf);
	    bits[idx++] = (rem == 1) ? verinum::V1 : verinum::V0;
      }

      assert(strcmp(buf, "0") == 0);

	/* Now calculate the minimum number of bits needed to
	   represent this unsigned number. */
      unsigned size = tmp_size;
      while ((size > 1) && (bits[size-1] == verinum::V0))
	    size -= 1;

	/* Now account for the signedness. Don't leave a 1 in the high
	   bit if this is a signed number. */
      if (signed_flag && (bits[size-1] == verinum::V1)) {
	    size += 1;
	    assert(size <= tmp_size);
      }

        /* Since we never have the real number of bits that a decimal
           number represents we do not check for extra bits. */
//      if (based_size > 0) { }

	/* IEEE 1800-2023 5.7.1: an unsized number is "at least 32" bits
	   wide. Strict width makes it exactly 32 unless its value needs
	   more; such a literal keeps the width it needs instead of being
	   truncated to a different value (user ruling 2026-11-16, #2365). */
      verinum*res = new verinum(bits, size, false);
      res->has_sign(signed_flag);

      delete[]bits;
      return res;
}

/*
 * Convert a string to a scale value ("1" -> 0, "10" -> 1, "100" -> 2).
 * We have already checked the string is valid.
 */
static int get_timescale_scale(const char *cp)
{
	/* Skip the 1 digit. */
      assert(*cp == '1');
      cp += 1;

	/* Check the number of zeros after the 1. */
      int scale = strspn(cp, "0");
      assert(scale < 3);
      cp += scale;

      assert(*cp == '\0');
      return scale;
}

/*
 * Convert a scale and a units string to a time unit or precision.
 * We have already checked the string is valid.
 */
static int get_timescale_const(int scale, const char *units)
{
      if (strncmp("s", units, 1) == 0) {
	    return scale;

      } else if (strncmp("ms", units, 2) == 0) {
	    return scale - 3;

      } else if (strncmp("us", units, 2) == 0) {
	    return scale - 6;

      } else if (strncmp("ns", units, 2) == 0) {
	    return scale - 9;

      } else if (strncmp("ps", units, 2) == 0) {
	    return scale - 12;

      } else if (strncmp("fs", units, 2) == 0) {
	    return scale - 15;

      }
      assert(0);
      return 0;
}

/*
 * Process either a pull0 or a pull1.
 */
static void process_ucdrive(const char*txt)
{
      UCDriveType ucd = UCD_NONE;

      const char*cp = txt;
      if (strncmp("pull", cp, 4) != 0) {
	    VLerror(yylloc, "error: pull required for `unconnected_drive "
	                    "directive.");
	    return;
      }
      cp += 4;
      if (*cp == '0') ucd = UCD_PULL0;
      else if (*cp == '1') ucd = UCD_PULL1;
      else {
	    VLerror(yylloc, "error: `unconnected_drive does not support "
                            "'pull%c'.", *cp);
	    return;
      }
      cp += 1;
      if (*cp != '\0') {
	    VLerror(yylloc, "error: Invalid `unconnected_drive directive "
	                    "(extra garbage after pull direction).");
	    return;
      }

      uc_drive = ucd;
}

int yywrap(void)
{
      return 1;
}

/*
 * The line directive matches lines of the form #line "foo" N and
 * calls this function. Here I parse out the file name and line
 * number, and change the yylloc to suite.
 */
static void line_directive()
{
      char *cpr;
	/* Skip any leading space. */
      char *cp = strchr(yytext, '#');
	/* Skip the #line directive. */
      assert(strncmp(cp, "#line", 5) == 0);
      cp += 5;
	/* Skip the space after the #line directive. */
      cp += strspn(cp, " \t");

	/* Find the starting " and skip it. */
      char *fn_start = strchr(cp, '"');
      if (cp != fn_start) {
	    VLerror(yylloc, "error: Invalid #line directive (file name start).");
	    return;
      }
      fn_start += 1;

	/* Find the last ". */
      char *fn_end = strrchr(fn_start, '"');
      if (!fn_end) {
	    VLerror(yylloc, "error: Invalid #line directive (file name end).");
	    return;
      }

	/* Copy the file name and assign it to yylloc. */
      char*buf = new char[fn_end-fn_start+1];
      strncpy(buf, fn_start, fn_end-fn_start);
      buf[fn_end-fn_start] = 0;

	/* Skip the space after the file name. */
      cp = fn_end;
      cp += 1;
      cpr = cp;
      cpr += strspn(cp, " \t");
      if (cp == cpr) {
	    VLerror(yylloc, "error: Invalid #line directive (missing space "
	                    "after file name).");
	    delete[] buf;
	    return;
      }
      cp = cpr;

	/* Get the line number and verify that it is correct. */
      unsigned long lineno = strtoul(cp, &cpr, 10);
      if (cp == cpr) {
	    VLerror(yylloc, "error: Invalid line number for #line directive.");
	    delete[] buf;
	    return;
      }
      cp = cpr;

	/* Verify that only space is left. */
      cpr += strspn(cp, " \t");
      if ((size_t)(cpr-yytext) != strlen(yytext)) {
	    VLerror(yylloc, "error: Invalid #line directive (extra garbage "
	                    "after line number).");
	    delete[] buf;
	    return;
      }

	/* Now we can assign the new values to yyloc. */
      yylloc.text = set_file_name(buf);
      yylloc.first_line = lineno;
      lexor_column_known = false;
}

/*
 * The line directive matches lines of the form `line N "foo" M and
 * calls this function. Here I parse out the file name and line
 * number, and change the yylloc to suite. M is ignored.
 */
static bool line_directive2()
{
      char *cpr;
	/* Skip any leading space. */
      char *cp = strchr(yytext, '`');
	/* Skip the `line directive. */
      assert(strncmp(cp, "`line", 5) == 0);
      cp += 5;

	/* strtol skips leading space. */
      long lineno = strtol(cp, &cpr, 10);
      if (cp == cpr) {
	    VLerror(yylloc, "error: Invalid line number for `line directive.");
	    return false;
      }
      if (lineno < 1) {
	    VLerror(yylloc, "error: Line number for `line directive most be greater than zero.");
	    return false;
      }
      cp = cpr;

	/* Skip the space between the line number and the file name. */
      cpr += strspn(cp, " \t");
      if (cp == cpr) {
	    VLerror(yylloc, "error: Invalid `line directive (missing space "
	                    "after line number).");
	    return false;
      }
      cp = cpr;

	/* Find the starting " and skip it. */
      char *fn_start = strchr(cp, '"');
      if (cp != fn_start) {
	    VLerror(yylloc, "error: Invalid `line directive (file name start).");
	    return false;
      }
      fn_start += 1;

	/* Find the last ". */
      char*fn_end = strrchr(fn_start, '"');
      if (!fn_end) {
	    VLerror(yylloc, "error: Invalid `line directive (file name end).");
	    return false;
      }

	/* Skip the space after the file name. */
      cp = fn_end + 1;
      cpr = cp;
      cpr += strspn(cp, " \t");
      if (cp == cpr) {
	    VLerror(yylloc, "error: Invalid `line directive (missing space "
	                    "after file name).");
	    return false;
      }
      cp = cpr;

	/* Level zero is emitted by ivlpp when it starts a top-level source. */
      if (strspn(cp, "012") != 1) {
	    VLerror(yylloc, "error: Invalid level for `line directive.");
	    return false;
      }
      const unsigned level = static_cast<unsigned>(*cp - '0');
      cp += 1;

	/* Verify that only space and/or a single line comment is left. */
      cp += strspn(cp, " \t");
      if (strncmp(cp, "//", 2) != 0 &&
          (size_t)(cp-yytext) != strlen(yytext)) {
	    VLerror(yylloc, "error: Invalid `line directive (extra garbage "
	                    "after level).");
	    return false;
      }

	/* Copy the file name and assign it and the line number to yylloc.  If
	 * a malformed modport is still open when ivlpp advances to another
	 * top-level source, return a parser recovery token at the old EOF
	 * location. YY_USER_ACTION first supplies the matching endinterface,
	 * then installs the new location before scanning the first real token
	 * from that source. */
      char*buf = new char[fn_end-fn_start+1];
      strncpy(buf, fn_start, fn_end-fn_start);
      buf[fn_end-fn_start] = 0;

	  const char*next_file = set_file_name(buf);
	  const bool boundary = level == 0 && pform_modport_item_pending()
		&& yylloc.text && strcmp(yylloc.text, next_file) != 0;
	  if (boundary) {
		pending_source_location = true;
		pending_source_file = next_file;
		pending_source_line = static_cast<unsigned>(lineno-1);
		pending_source_close_token = K_endinterface;
		if (yylloc.first_line > 1)
		      yylloc.first_line -= 1;
		return true;
	  }

	  yylloc.text = next_file;
	  yylloc.first_line = lineno-1;
	  lexor_column_known = false;
	  return false;
}

/*
 * Reset all compiler directives. This will be called when a `resetall
 * directive is encountered or when a new compilation unit is started.
 */
static void reset_all()
{
      pform_set_default_nettype(NetNet::WIRE, yylloc.text, yylloc.first_line);
      in_celldefine = false;
      uc_drive = UCD_NONE;
      with_clause_pending = false;
      with_clause_depth = 0;
      item_names_type_here = false;
      pform_set_timescale(def_ts_units, def_ts_prec, 0, 0);
}

extern FILE*vl_input;

/* Built-in source text for the lexer to scan instead of vl_input, or nil.
   pform.cc uses this to parse the std package classes. */
static const char*builtin_source = 0;
void lexor_scan_builtin(const char*text)
{
      builtin_source = text;
}

void reset_lexor()
{
      if (builtin_source)
	    yy_scan_string(builtin_source);
      else
	    yyrestart(vl_input);
      BEGIN(0);
      yylloc.first_line = 1;
      lexor_column = 1;
      lexor_column_known = true;
      lexor_attempt_text = 0;

	/* Announce the first file name. */
      yylloc.text = set_file_name(strdupnew(vl_file.c_str()));

      comment_enter = 0;
      fsm_pragma_comment.clear();
      in_module = false;
      in_UDP = false;
      in_function_header = false;
      scoped_function_header_name = false;
      ordinary_function_header_name = false;
      ts_state = 0;
      ts_scale = 0;
      ts_unit = 0;
      ts_prec = 0;
      in_package_scope = 0;

      if (separate_compilation) {
	    reset_all();
	    if (!keyword_mask_stack.empty()) {
		  lexor_keyword_mask = keyword_mask_stack.back();
		  keyword_mask_stack.clear();
	    }
      }
}

/*
 * Modern version of flex (>=2.5.9) can clean up the scanner data.
 */
void destroy_lexor()
{
# ifdef FLEX_SCANNER
#   if YY_FLEX_MAJOR_VERSION >= 2 && YY_FLEX_MINOR_VERSION >= 5
#     if YY_FLEX_MINOR_VERSION > 5 || defined(YY_FLEX_SUBMINOR_VERSION) && YY_FLEX_SUBMINOR_VERSION >= 9
    yylex_destroy();
#     endif
#   endif
# endif
}
