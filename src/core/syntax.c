#include "core/syntax.h"
#include "support/path.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#else
#  include <dirent.h>
#endif

/* Scanner flags carried by a definition. */
enum {
    SYN_F_CI = 1u << 0,       /* keywords/type names compare ASCII case-insensitively */
    SYN_F_TRIPLE = 1u << 1,   /* Python-style """ and ''' multiline strings */
    SYN_F_BACKTICK = 1u << 2, /* `...` may span lines (JS/Go raw strings) */
    SYN_F_PROP_COLON = 1u << 3, /* identifier followed by ':' is a key/property */
    SYN_F_PHP = 1u << 4,      /* <?php and ?> are keywords */
    SYN_F_HASH_WORD = 1u << 5, /* #include-style directives are keywords */
    SYN_F_MARKUP = 1u << 6,   /* HTML/XML tags, attributes and comments */
    SYN_F_MARKDOWN = 1u << 7, /* headings, fences, list markers and code spans */
    SYN_F_TEMPLATE = 1u << 8, /* `...` is a template literal with ${...} code */
    SYN_F_NESTED_COMMENT = 1u << 9, /* block comments nest */
    SYN_F_FSTRING = 1u << 10, /* Python f-strings interpolate {...} */
    SYN_F_HASH_INTERP = 1u << 11 /* double-quoted strings interpolate #{...} (Ruby) */
};

enum {
    SYN_MAX_LINE_COMMENTS = 4,
    SYN_MAX_BLOCK_COMMENTS = 2
};

struct yamd_syntax_definition {
    const char *name;
    const char *aliases;      /* space separated, no leading/trailing space */
    const char *keywords;     /* space separated */
    const char *literals;
    const char *types;
    const char *line_comments; /* space separated markers */
    const char *block_start[SYN_MAX_BLOCK_COMMENTS];
    const char *block_end[SYN_MAX_BLOCK_COMMENTS];
    int block_count;
    unsigned flags;
    int plain;
    int builtin;
};

/* ---- built-in language data --------------------------------------------- */

#define KW_C                                                                                           \
    "auto break case char const continue default do double else enum extern float for goto if "      \
    "inline int long register restrict return short signed sizeof static struct switch typedef "     \
    "union unsigned void volatile while"
#define KW_CXX                                                                                          \
    KW_C " alignas alignof and and_eq asm bitand bitor bool catch class compl concept consteval "      \
         "constexpr constinit const_cast co_await co_return co_yield decltype delete dynamic_cast "     \
         "explicit export friend mutable namespace new noexcept not not_eq nullptr operator or or_eq " \
         "private protected public reinterpret_cast requires static_assert static_cast template "      \
         "this thread_local throw try typeid typename using virtual wchar_t xor xor_eq override final"
#define KW_CSHARP                                                                                      \
    "abstract as base bool break byte case catch char checked class const continue decimal default "   \
    "delegate do double else enum event explicit extern false finally fixed float for foreach goto "   \
    "if implicit in int interface internal is lock long namespace new null object operator out "        \
    "override params private protected public readonly ref return sbyte sealed short sizeof "          \
    "stackalloc static string struct switch this throw true try typeof uint ulong unchecked unsafe "   \
    "ushort using virtual void volatile while async await var get set init record"
#define KW_JAVA                                                                                        \
    "abstract assert boolean break byte case catch char class const continue default do double else "   \
    "enum extends final finally float for goto if implements import instanceof int interface long "     \
    "native new package private protected public return short static strictfp super switch "           \
    "synchronized this throw throws transient try void volatile while var record sealed permits yield"
#define KW_JS                                                                                          \
    "async await break case catch class const continue debugger default delete do else export "         \
    "extends finally for function if import in instanceof let new of return static super switch "     \
    "this throw try typeof var void while with yield"
#define KW_TS                                                                                          \
    KW_JS " abstract any as asserts boolean declare enum implements infer interface is keyof module "  \
          "namespace never number object override private protected public readonly require "          \
          "satisfies string symbol type unique unknown"
#define KW_PYTHON                                                                                      \
    "and as assert async await break class continue def del elif else except finally for from global " \
    "if import in is lambda nonlocal not or pass raise return try while with yield match case"
#define KW_GO                                                                                          \
    "break case chan const continue default defer else fallthrough for func go goto if import "        \
    "interface map package range return select struct switch type var"
#define KW_RUST                                                                                        \
    "as async await break const continue crate dyn else enum extern fn for if impl in let loop match " \
    "mod move mut pub ref return self Self static struct super trait type unsafe use where while"
#define KW_RUBY                                                                                        \
    "alias and begin break case class def defined do else elsif end ensure for if in module next not " \
    "or redo rescue retry return self super then undef unless until when while yield"
#define KW_PHP                                                                                         \
    "abstract and array as break callable case catch class clone const continue declare default do "   \
    "echo else elseif empty enddeclare endfor endforeach endif endswitch endwhile eval exit extends "   \
    "final finally fn for foreach function global goto if implements include include_once instanceof " \
    "insteadof interface isset list match namespace new or print private protected public readonly "    \
    "require require_once return static switch throw trait try unset use var while xor yield"
#define KW_SWIFT                                                                                       \
    "associatedtype class deinit enum extension fileprivate func import init inout internal let open " \
    "operator private protocol public static struct subscript typealias var break case continue "      \
    "default defer do else fallthrough for guard if in repeat return switch where while as catch is "   \
    "rethrows super self Self throw throws try async await actor some any"
#define KW_KOTLIN                                                                                      \
    "as break class continue do else for fun if in interface is object package return super this "     \
    "throw try typealias typeof val var when while by catch constructor delegate dynamic field file "  \
    "finally get import init param property receiver set setparam where actual abstract annotation "   \
    "companion const crossinline data enum expect external final infix inline inner internal "        \
    "lateinit noinline open operator out override private protected public reified sealed suspend "   \
    "tailrec vararg"
#define KW_SCALA                                                                                       \
    "abstract case catch class def do else extends false final finally for forSome if implicit "       \
    "import lazy match new null object override package private protected return sealed super this "  \
    "throw trait try true type val var while with yield"
#define KW_DART                                                                                        \
    "abstract as assert async await break case catch class const continue covariant default "          \
    "deferred do dynamic else enum export extends extension external factory false final finally "      \
    "for get hide if implements import in interface is late library mixin new null on operator part "   \
    "required rethrow return set show static super switch sync this throw true try typedef var void "   \
    "while with yield"
#define KW_OBJC                                                                                        \
    KW_C " @interface @implementation @end @property @synthesize @dynamic @protocol @class "          \
         "@selector @encode @try @catch @finally @throw @synchronized @autoreleasepool @optional "     \
         "@required @public @private @protected @package"
#define KW_SHELL                                                                                       \
    "if then else elif fi case esac for select while until do done in function time return exit "      \
    "export local readonly declare typeset unset shift eval exec source alias unalias echo printf "    \
    "cd pwd test"
#define KW_POWERSHELL                                                                                  \
    "begin break catch class continue data define do dynamicparam else elseif end enum exit filter "    \
    "finally for foreach from function hidden if in param process return switch throw trap try until " \
    "using var while workflow"
#define KW_SQL                                                                                         \
    "SELECT FROM WHERE INSERT INTO VALUES UPDATE SET DELETE CREATE TABLE DROP ALTER JOIN LEFT RIGHT "   \
    "INNER OUTER FULL CROSS ON GROUP BY ORDER HAVING LIMIT OFFSET AS AND OR NOT IS IN LIKE BETWEEN "    \
    "EXISTS DISTINCT UNION ALL PRIMARY KEY FOREIGN REFERENCES UNIQUE CHECK DEFAULT INDEX VIEW "        \
    "TRIGGER PROCEDURE DATABASE SCHEMA IF BEGIN COMMIT ROLLBACK TRANSACTION GRANT REVOKE"
#define KW_CSS                                                                                         \
    "@media @import @charset @keyframes @font-face @supports @page @namespace important inherit "      \
    "initial unset revert auto none block inline flex grid absolute relative fixed sticky"
#define KW_LUA                                                                                         \
    "and break do else elseif end for function goto if in local not or repeat return then until while"
#define KW_PERL                                                                                        \
    "my our sub if elsif else unless while until for foreach do last next redo goto return package "    \
    "use require eval die warn print open close"
#define KW_R                                                                                           \
    "if else repeat while function for next break return library require"
#define KW_HASKELL                                                                                     \
    "case class data default deriving do else foreign if import in infix infixl infixr instance let "  \
    "module newtype of then type where"
#define KW_NONE ""
#define KW_CSHARP_LIT "true false null"
#define KW_JS_LIT "true false null undefined NaN Infinity"
#define KW_PY_LIT "True False None"
#define KW_GO_LIT "true false iota nil"
#define KW_RUST_LIT "true false"
#define KW_RUBY_LIT "true false nil"
#define KW_PHP_LIT "true false null"
#define KW_SWIFT_LIT "true false nil"
#define KW_KOTLIN_LIT "true false null"
#define KW_SCALA_LIT "true false null"
#define KW_DART_LIT "true false null"
#define KW_OBJC_LIT "nil Nil YES NO NULL"
#define KW_SHELL_LIT "true false"
#define KW_PS_LIT "$true $false $null"
#define KW_SQL_LIT "NULL TRUE FALSE"
#define KW_JSON_LIT "true false null"
#define KW_YAML_LIT "true false null yes no on off"
#define KW_TOML_LIT "true false"
#define KW_LUA_LIT "true false nil"
#define KW_R_LIT "TRUE FALSE NULL NA NaN Inf"
#define KW_HASKELL_LIT "True False"

#define TY_C "size_t ssize_t ptrdiff_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t FILE bool"
#define TY_CSHARP "bool byte sbyte short ushort int uint long ulong float double decimal char string object void var"
#define TY_JAVA "boolean byte short int long float double char void String Object List Map Set Integer"
#define TY_PY "int float str bool list dict tuple set bytes object complex range"
#define TY_GO "bool byte complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune string uint uint8 uint16 uint32 uint64 uintptr any"
#define TY_RUST "bool char str i8 i16 i32 i64 i128 isize u8 u16 u32 u64 u128 usize f32 f64 String Vec Option Result Box"
#define TY_RUBY "String Integer Float Array Hash Symbol"
#define TY_PHP "int string float bool array object mixed void iterable"
#define TY_SWIFT "Int String Bool Double Float Array Dictionary Set Optional"
#define TY_KOTLIN "Int Long Short Byte Float Double Boolean Char String Array List Map Set Any Unit"
#define TY_SCALA "Int Long Double Float Boolean Char String Array List Map Set Option Either Unit Any"
#define TY_DART "int double num String bool List Map Set Object Future"
#define TY_OBJC "id Class SEL IMP BOOL NSInteger NSUInteger CGFloat NSObject NSString NSArray NSDictionary"
#define TY_SQL "INT INTEGER BIGINT SMALLINT TINYINT TEXT VARCHAR CHAR DATE TIME TIMESTAMP BOOLEAN DECIMAL NUMERIC FLOAT DOUBLE REAL BLOB"
#define TY_HASKELL "Int Integer String Bool Char Float Double Maybe Just Nothing Either IO"

#define B(name_, alias_, kw_, lit_, ty_, lc_, bs_, be_, fl_, plain_) \
    { name_, alias_, kw_, lit_, ty_, lc_, { bs_, "" }, { be_, "" }, \
      (sizeof(bs_) > 1 && sizeof(be_) > 1) ? 1 : 0, fl_, plain_, 1 }

static const yamd_syntax_definition k_builtins[] = {
    /* --- the thirty core languages (TC-CODE-001) --- */
    B("c", "c h", KW_C, "NULL true false", TY_C, "//", "/*", "*/", SYN_F_HASH_WORD, 0),
    B("cpp", "c++ cc cxx hpp hxx", KW_CXX, "NULL true false nullptr", TY_C, "//", "/*", "*/",
      SYN_F_HASH_WORD, 0),
    B("csharp", "c# cs c-sharp", KW_CSHARP, KW_CSHARP_LIT, TY_CSHARP, "//", "/*", "*/", 0, 0),
    B("java", "java", KW_JAVA, "true false null", TY_JAVA, "//", "/*", "*/", 0, 0),
    B("javascript", "js jsx node", KW_JS, KW_JS_LIT, "Array Object String Number Boolean Promise Map Set Math JSON",
      "//", "/*", "*/", SYN_F_BACKTICK | SYN_F_TEMPLATE, 0),
    B("typescript", "ts tsx", KW_TS, KW_JS_LIT,
      "string number boolean any void never unknown object Array Promise Record Map Set", "//", "/*", "*/",
      SYN_F_BACKTICK | SYN_F_TEMPLATE, 0),
    B("python", "py python3", KW_PYTHON, KW_PY_LIT, TY_PY, "#", "", "",
      SYN_F_TRIPLE | SYN_F_FSTRING, 0),
    B("go", "golang", KW_GO, KW_GO_LIT, TY_GO, "//", "/*", "*/", SYN_F_BACKTICK, 0),
    B("rust", "rs", KW_RUST, KW_RUST_LIT, TY_RUST, "//", "/*", "*/", SYN_F_NESTED_COMMENT, 0),
    B("ruby", "rb", KW_RUBY, KW_RUBY_LIT, TY_RUBY, "#", "", "", SYN_F_HASH_INTERP, 0),
    B("php", "php5 php7 php8", KW_PHP, KW_PHP_LIT, TY_PHP, "// #", "/*", "*/", SYN_F_PHP, 0),
    B("swift", "swift", KW_SWIFT, KW_SWIFT_LIT, TY_SWIFT, "//", "/*", "*/", SYN_F_NESTED_COMMENT, 0),
    B("kotlin", "kt kts", KW_KOTLIN, KW_KOTLIN_LIT, TY_KOTLIN, "//", "/*", "*/", SYN_F_NESTED_COMMENT, 0),
    B("scala", "scala", KW_SCALA, KW_SCALA_LIT, TY_SCALA, "//", "/*", "*/", SYN_F_NESTED_COMMENT, 0),
    B("dart", "dart", KW_DART, KW_DART_LIT, TY_DART, "//", "/*", "*/", 0, 0),
    B("objective-c", "objc obj-c objectivec", KW_OBJC, KW_OBJC_LIT, TY_OBJC, "//", "/*", "*/", 0, 0),
    B("shell", "sh bash zsh shell-script ksh", KW_SHELL, KW_SHELL_LIT, "", "#", "", "", 0, 0),
    B("powershell", "ps ps1 pwsh posh", KW_POWERSHELL, KW_PS_LIT, "", "#", "<#", "#>", 0, 0),
    B("sql", "mysql postgresql postgres sqlite plsql tsql", KW_SQL, KW_SQL_LIT, TY_SQL, "--", "/*", "*/",
      SYN_F_CI, 0),
    B("html", "htm xhtml", KW_NONE, "", "", "", "<!--", "-->", SYN_F_MARKUP, 0),
    B("css", "css", KW_CSS, "", "", "", "/*", "*/", SYN_F_PROP_COLON, 0),
    B("xml", "xml svg xsl", KW_NONE, "", "", "", "<!--", "-->", SYN_F_MARKUP, 0),
    B("json", "json json5 jsonc", KW_NONE, KW_JSON_LIT, "", "", "", "", SYN_F_PROP_COLON, 0),
    B("yaml", "yml", KW_NONE, KW_YAML_LIT, "", "#", "", "", SYN_F_PROP_COLON, 0),
    B("toml", "toml", KW_NONE, KW_TOML_LIT, "", "#", "", "", SYN_F_PROP_COLON, 0),
    B("lua", "lua", KW_LUA, KW_LUA_LIT, "", "--", "--[[", "]]", 0, 0),
    B("perl", "pl pm", KW_PERL, "undef", "", "#", "", "", 0, 0),
    B("r", "r rscript", KW_R, KW_R_LIT, "", "#", "", "", 0, 0),
    B("haskell", "hs", KW_HASKELL, KW_HASKELL_LIT, TY_HASKELL, "--", "{-", "-}", SYN_F_NESTED_COMMENT, 0),
    B("markdown", "md gfm", KW_NONE, "", "", "", "", "", SYN_F_MARKDOWN, 0),

    /* --- the rest of the Typora language list (TC-CODE-003) --- */
    B("plaintext", "text txt plain none", KW_NONE, "", "", "", "", "", 0, 1),
    B("asp", "asp classic-asp", "If Then Else End If For Next While Do Loop Function Sub Dim Set Response Request True False",
      "True False", "", "' rem", "", "", SYN_F_CI, 0),
    B("aspx", "aspx asp.net", "If Then Else End If For Next While Do Loop Function Sub Dim Set Response Request True False",
      "True False", "", "' rem", "", "", SYN_F_CI, 0),
    B("groovy", "gradle", "def class interface public private protected static final void if else for while return import package new true false null",
      "true false null", "String List Map Set Integer", "//", "/*", "*/", SYN_F_TRIPLE, 0),
    B("julia", "jl", "function end if elseif else for while begin let struct mutable return using import export module const global local true false nothing",
      "true false nothing", "Int Float64 String Bool Array Symbol", "#", "#=", "=#", SYN_F_TRIPLE, 0),
    B("elixir", "ex exs", "def defp defmodule do end if unless case cond fn for with return import alias use true false nil",
      "true false nil", "", "#", "", "", 0, 0),
    B("erlang", "erl hrl", "after begin case catch end fun if let of receive try when andalso orelse not bnot true false",
      "true false", "", "%", "", "", 0, 0),
    B("clojure", "clj cljs edn", "def defn defmacro fn let if do loop recur when cond case ns require import true false nil",
      "true false nil", "", ";", "", "", 0, 0),
    B("lisp", "elisp common-lisp emacs-lisp", "defun defvar defmacro lambda let if cond loop when unless progn setq true false nil t",
      "t nil", "", ";", "", "", 0, 0),
    B("scheme", "scm", "define lambda let let* if cond else begin set! quote true false nil", "true false nil", "", ";",
      "#|", "|#", SYN_F_NESTED_COMMENT, 0),
    B("ocaml", "ml mli", "let rec and in fun function match with | if then else module open type struct end true false",
      "true false", "int string bool list option", "", "(*", "*)", SYN_F_NESTED_COMMENT, 0),
    B("fsharp", "fs fsx fsi", "let rec and in fun function match with if then else module open type interface class struct end true false null",
      "true false null", "int string bool list option", "//", "(*", "*)", SYN_F_TRIPLE | SYN_F_NESTED_COMMENT, 0),
    B("vb", "vbnet vb.net", "Dim As If Then Else ElseIf End Sub Function For Next While Do Loop Select Case Return Public Private Module Class True False Nothing",
      "True False Nothing", "String Integer Boolean Double", "'", "", "", SYN_F_CI, 0),
    B("vbscript", "vbs", "Dim If Then Else End Sub Function For Next While Do Loop Select Case True False Nothing",
      "True False Nothing", "String Integer Boolean", "'", "", "", SYN_F_CI, 0),
    B("cobol", "cbl", "IDENTIFICATION DIVISION PROGRAM-ID SECTION DATA WORKING-STORAGE PROCEDURE DIVISION IF ELSE END-IF PERFORM MOVE TO DISPLAY STOP RUN PIC",
      "", "", "*", "", "", SYN_F_CI, 0),
    B("fortran", "f90 f95 f", "program end subroutine function if then else endif do enddo integer real logical character print write call return module contains",
      ".true. .false.", "integer real logical character", "!", "", "", 0, 0),
    B("pascal", "delphi pp pas", "program begin end var const procedure function if then else for while do repeat until case of record type array true false",
      "true false", "integer real boolean string char", "//", "{", "}", 0, 0),
    B("prolog", "plg", "is mod div if then else not true false fail", "true false", "", "%", "/*", "*/", 0, 0),
    B("tcl", "tcl", "proc if else elseif for foreach while switch set return break continue global variable expr",
      "", "", "#", "", "", 0, 0),
    B("awk", "gawk mawk", "BEGIN END if else while do for in print printf function return break continue next",
      "", "", "#", "", "", 0, 0),
    B("sed", "sed", "s a i d p y q b t r", "", "", "#", "", "", 0, 0),
    B("vim", "viml vimscript", "let set if else elseif endif for endfor while endwhile function endfunction call return execute normal",
      "v:true v:false v:null", "", "\"", "", "", 0, 0),
    B("nginx", "nginx nginxconf", "server location upstream http events worker_processes listen server_name root proxy_pass return if",
      "on off", "", "#", "", "", 0, 0),
    B("dockerfile", "docker dockerfile", "FROM RUN CMD LABEL MAINTAINER EXPOSE ENV ADD COPY ENTRYPOINT VOLUME USER WORKDIR ARG ONBUILD STOPSIGNAL HEALTHCHECK SHELL",
      "", "", "#", "", "", SYN_F_CI, 0),
    B("makefile", "make mk", "define endef ifeq ifneq ifdef ifndef else endif include export unexport override phony",
      "", "", "#", "", "", 0, 0),
    B("cmake", "cmake", "cmake_minimum_required project add_executable add_library target_link_libraries set if elseif else endif foreach endforeach function endfunction message option include install",
      "ON OFF TRUE FALSE", "", "#", "", "", SYN_F_CI, 0),
    B("diff", "patch udiff", "", "", "", "", "", "", 0, 0),
    B("latex", "tex", "begin end section subsection documentclass usepackage textbf textit frac sum int left right",
      "", "", "%", "", "", 0, 0),
    B("graphql", "gql", "query mutation subscription fragment on type interface union enum input schema scalar directive extend implements",
      "true false null", "String Int Float Boolean ID", "#", "", "", SYN_F_TRIPLE, 0),
    B("protobuf", "proto protobuf", "syntax package import option message enum service rpc returns repeated optional required reserved oneof map",
      "true false", "int32 int64 uint32 uint64 string bool bytes double float", "//", "/*", "*/", 0, 0),
    B("vue", "vue", KW_JS " template script style", KW_JS_LIT, "", "//", "/*", "*/",
      SYN_F_BACKTICK | SYN_F_TEMPLATE, 0),
    B("svelte", "svelte", KW_JS " script style", KW_JS_LIT, "", "//", "/*", "*/",
      SYN_F_BACKTICK | SYN_F_TEMPLATE, 0),
    B("handlebars", "hbs mustache", "if unless each with else this true false", "true false", "", "", "{{!", "}}", 0, 0),
    B("ejs", "ejs", KW_JS, KW_JS_LIT, "", "//", "/*", "*/", 0, 0),
    B("pug", "jade pug", "extends block append prepend include mixin if else unless each while case when default",
      "true false null", "", "//", "", "", 0, 0),
    B("stylus", "styl stylus", "@import @media @extend", "", "", "//", "/*", "*/", SYN_F_PROP_COLON, 0),
    B("scss", "scss", "@import @media @mixin @include @extend @use @forward @function @return @if @else @each @for @while",
      "true false null", "", "//", "/*", "*/", SYN_F_PROP_COLON, 0),
    B("sass", "sass", "@import @media @mixin @include @extend @use @function @return @if @else", "true false null", "",
      "//", "", "", SYN_F_PROP_COLON, 0),
    B("less", "less", "@import @media @mixin @extend", "true false null", "", "//", "/*", "*/", SYN_F_PROP_COLON, 0),
    B("coffeescript", "coffee coffeescript", "if then else unless for in of while until loop return class extends new try catch finally throw true false yes no null undefined",
      "true false yes no null undefined", "", "#", "###", "###", SYN_F_TRIPLE, 0),
    B("matlab", "matlab octave", "function end if elseif else for while switch case otherwise try catch return break continue global persistent classdef properties methods true false",
      "true false", "double single char logical int32 uint8", "%", "%{", "%}", 0, 0),
    B("solidity", "sol", "pragma solidity contract interface library function modifier event struct enum mapping if else for while return require revert emit public private internal external view pure payable memory storage calldata returns",
      "true false", "uint256 uint8 address bool string bytes", "//", "/*", "*/", 0, 0),
    B("verilog", "v", "module endmodule input output inout wire reg assign always initial begin end if else case endcase for while",
      "", "", "//", "/*", "*/", 0, 0),
    B("vhdl", "vhd", "entity architecture begin end if then else elsif case when process signal port map library use",
      "", "", "--", "", "", SYN_F_CI, 0),
    B("systemverilog", "sv", "module endmodule interface endinterface class endclass function endfunction task endtask always_ff always_comb logic bit",
      "", "", "//", "/*", "*/", 0, 0),
    B("assembly", "asm nasm gas", "mov add sub mul div and or xor not shl shr push pop call ret jmp je jne jz jnz cmp test lea inc dec nop hlt section global extern",
      "", "", ";", "", "", SYN_F_CI, 0),
    B("zig", "zig", "const var fn struct enum union if else while for switch return break continue defer errdefer try catch comptime pub test",
      "true false null undefined", "i32 u32 usize f64 bool u8 void", "//", "", "", 0, 0),
    B("nim", "nim", "proc func var let const if elif else for while case of return break continue import export type object enum ref ptr true false nil",
      "true false nil", "int float string bool seq", "#", "#[", "]#", SYN_F_NESTED_COMMENT, 0),
    B("crystal", "cr", "def end if else elsif unless while until case when class module struct macro require include extend true false nil",
      "true false nil", "Int32 Int64 Float64 String Bool Array Hash", "#", "", "", 0, 0),
    B("d", "d", KW_CXX " module import class interface struct template mixin unittest", "true false null",
      "int uint long ulong float double bool string", "//", "/*", "*/", 0, 0),
    B("ada", "adb ads ada", "procedure function package begin end if then else elsif for while loop return declare is record type",
      "true false", "Integer Float Boolean String", "--", "", "", SYN_F_CI, 0),
    B("glsl", "glsl vertex fragment", "uniform attribute varying precision in out inout void float vec2 vec3 vec4 mat4 sampler2D if else for while return",
      "true false", "", "//", "/*", "*/", 0, 0),
    B("hlsl", "hlsl", "cbuffer struct Texture2D SamplerState float3 float4 float4x4 if else for while return true false",
      "true false", "", "//", "/*", "*/", 0, 0),
    B("wgsl", "wgsl", "struct fn let var var if else for loop while return true false", "true false", "f32 i32 u32 vec4f",
      "//", "/*", "*/", 0, 0),
    B("cuda", "cu cuh cuda", KW_CXX " __global__ __device__ __host__ __shared__ __constant__ blockIdx threadIdx blockDim gridDim",
      "true false", "", "//", "/*", "*/", 0, 0),
    B("csv", "csv", KW_NONE, "", "", "", "", "", 0, 1),
    B("tsv", "tsv", KW_NONE, "", "", "", "", "", 0, 1),
    B("restructuredtext", "rst restructuredtext", KW_NONE, "", "", "", "", "", 0, 0),
    B("asciidoc", "adoc asciidoc", KW_NONE, "", "", "//", "", "", 0, 0),
    B("org", "org", KW_NONE, "", "", "#", "", "", 0, 0),
    B("http", "http rest", "GET POST PUT PATCH DELETE HEAD OPTIONS TRACE CONNECT HTTP HTTPS", "", "", "#", "", "",
      SYN_F_CI, 0),
    B("ini", "ini cfg conf", KW_NONE, "true false yes no on off", "", "; #", "", "", 0, 0),
    B("properties", "properties env", KW_NONE, "true false", "", "# !", "", "", 0, 0),
    B("batch", "bat batch cmd", "echo set if else for do goto call exit rem pause cls cd copy move del",
      "", "", "REM ::", "", "", SYN_F_CI, 0),
    B("mermaid", "mermaid", "graph flowchart sequenceDiagram classDiagram stateDiagram erDiagram gantt pie journey",
      "", "", "%%", "", "", 0, 0),
    B("flow", "flow flowchart", "start end if else while do input output process", "", "", "//", "", "", 0, 0),
    B("plantuml", "plantuml puml", "actor boundary control entity database participant start stop if then else endif",
      "", "", "' /'", "", "", 0, 0),
    B("dot", "dot graphviz", "graph digraph subgraph node edge strict", "", "", "//", "/*", "*/", 0, 0),
    B("nginxconf", "nginx-conf", KW_NONE, "", "", "#", "", "", 0, 0)
};

#define BUILTIN_COUNT ((int)(sizeof k_builtins / sizeof k_builtins[0]))

/* ---- dynamic user definitions ------------------------------------------- */

typedef struct syn_user_node {
    yamd_syntax_definition *def;
    struct syn_user_node *next;
} syn_user_node;

static syn_user_node *g_user_head;
static syn_user_node *g_user_tail;

static char *syn_strdup_len(const char *s, size_t len) {
    char *copy = (char *)malloc(len + 1);
    if (!copy) return NULL;
    if (len) memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

static char *syn_strdup(const char *s) {
    return syn_strdup_len(s ? s : "", s ? strlen(s) : 0);
}

static void syn_free_def(yamd_syntax_definition *def) {
    int i;
    if (!def || def->builtin) return;
    free((void *)def->name);
    free((void *)def->aliases);
    free((void *)def->keywords);
    free((void *)def->literals);
    free((void *)def->types);
    free((void *)def->line_comments);
    for (i = 0; i < def->block_count; i++) {
        free((void *)def->block_start[i]);
        free((void *)def->block_end[i]);
    }
    free(def);
}

void yamd_syntax_clear_user(void) {
    syn_user_node *n = g_user_head;
    while (n) {
        syn_user_node *next = n->next;
        syn_free_def(n->def);
        free(n);
        n = next;
    }
    g_user_head = NULL;
    g_user_tail = NULL;
}

/* ---- small text helpers ------------------------------------------------- */

static int syn_ascii_lower(int c) {
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static int syn_ci_equal(const char *a, size_t alen, const char *b, size_t blen) {
    size_t i;
    if (alen != blen) return 0;
    for (i = 0; i < alen; i++)
        if (syn_ascii_lower((unsigned char)a[i]) != syn_ascii_lower((unsigned char)b[i])) return 0;
    return 1;
}

/* Does the space-separated list `list` contain the word [w, w + wlen)? The
 * list is bounded by NUL or by `list_len`; 0 length never matches. */
static int syn_list_has(const char *list, size_t list_len, const char *w, size_t wlen, int ci) {
    size_t i = 0;
    if (!list || !wlen) return 0;
    while (i < list_len) {
        size_t start;
        while (i < list_len && (list[i] == ' ' || list[i] == '\t' || list[i] == '\n')) i++;
        start = i;
        while (i < list_len && list[i] != ' ' && list[i] != '\t' && list[i] != '\n') i++;
        if (i > start) {
            size_t len = i - start;
            if (len == wlen) {
                if (ci ? syn_ci_equal(list + start, len, w, wlen)
                       : memcmp(list + start, w, wlen) == 0)
                    return 1;
            }
        }
    }
    return 0;
}

/* Replaces the definition's field with a joined copy: `old` + (sep + piece). */
static int syn_append_field(const char **field, const char *piece, size_t plen, int *cap_hint) {
    const char *old = *field;
    size_t old_len = old ? strlen(old) : 0;
    size_t need = old_len + (old_len ? 1 : 0) + plen + 1;
    char *joined = (char *)malloc(need);
    char *p;
    if (!joined) return -1;
    p = joined;
    if (old_len) {
        memcpy(p, old, old_len);
        p += old_len;
        *p++ = ' ';
    }
    if (plen) memcpy(p, piece, plen);
    p[plen] = '\0';
    free((void *)*field);
    *field = joined;
    (void)cap_hint;
    return 0;
}

static int syn_def_has_alias(const yamd_syntax_definition *def, const char *name, size_t len) {
    size_t start = 0, i = 0, nlen = strlen(def->name);
    if (syn_ci_equal(def->name, nlen, name, len)) return 1;
    if (!def->aliases) return 0;
    while (def->aliases[i]) {
        while (def->aliases[i] == ' ' || def->aliases[i] == '\t') i++;
        start = i;
        while (def->aliases[i] && def->aliases[i] != ' ' && def->aliases[i] != '\t') i++;
        if (i > start && syn_ci_equal(def->aliases + start, i - start, name, len)) return 1;
    }
    return 0;
}

/* ---- registry queries ---------------------------------------------------- */

const yamd_syntax_definition *yamd_syntax_lookup(const char *name, size_t len) {
    size_t end = 0;
    const syn_user_node *u;
    int i;

    if (!name || len == 0) return NULL;
    while (len > 0 && (*name == ' ' || *name == '\t' || *name == '\n' || *name == '\r')) {
        name++;
        len--;
    }
    if (len == 0) return NULL;
    while (end < len && name[end] != ' ' && name[end] != '\t' && name[end] != '\n' &&
           name[end] != '\r')
        end++;
    while (end > 0 && (name[end - 1] == '{' || name[end - 1] == '.')) end--;
    if (end == 0) return NULL;
    /* Strip a leading language- prefix some editors write ("lang-python"). */
    if (end > 5 && syn_ci_equal(name, 5, "lang-", 5)) {
        name += 5;
        end -= 5;
    }
    for (u = g_user_head; u; u = u->next)
        if (syn_def_has_alias(u->def, name, end)) return u->def;
    for (i = 0; i < BUILTIN_COUNT; i++)
        if (syn_def_has_alias(&k_builtins[i], name, end)) return &k_builtins[i];
    return NULL;
}

int yamd_syntax_language_count(void) {
    return BUILTIN_COUNT;
}

const yamd_syntax_definition *yamd_syntax_language(int index) {
    if (index < 0 || index >= BUILTIN_COUNT) return NULL;
    return &k_builtins[index];
}

static int syn_count_names_in(const char *aliases) {
    int n = 0;
    size_t i = 0;
    if (!aliases) return 0;
    while (aliases[i]) {
        while (aliases[i] == ' ') i++;
        if (!aliases[i]) break;
        n++;
        while (aliases[i] && aliases[i] != ' ') i++;
    }
    return n;
}

int yamd_syntax_alias_count(void) {
    int i, n = 0;
    for (i = 0; i < BUILTIN_COUNT; i++) n += 1 + syn_count_names_in(k_builtins[i].aliases);
    return n;
}

int yamd_syntax_alias(int index, char *out, size_t cap) {
    int i;
    if (index < 0 || !out || cap == 0) return 0;
    for (i = 0; i < BUILTIN_COUNT; i++) {
        const char *name = k_builtins[i].name;
        size_t len = strlen(name);
        if (index == 0) {
            if (len + 1 > cap) return 0;
            memcpy(out, name, len + 1);
            return 1;
        }
        index--;
        {
            const char *p = k_builtins[i].aliases;
            while (p && *p) {
                const char *start;
                size_t n;
                while (*p == ' ') p++;
                if (!*p) break;
                start = p;
                while (*p && *p != ' ') p++;
                n = (size_t)(p - start);
                if (index == 0) {
                    if (n + 1 > cap) return 0;
                    memcpy(out, start, n);
                    out[n] = '\0';
                    return 1;
                }
                index--;
            }
        }
    }
    return 0;
}

const char *yamd_syntax_name(const yamd_syntax_definition *def) {
    return def ? def->name : "";
}

int yamd_syntax_is_plain(const yamd_syntax_definition *def) {
    return def && def->plain;
}

/* ---- user grammar parsing ------------------------------------------------ */

static void syn_trim(const char **p, size_t *n) {
    const char *s = *p;
    size_t len = *n;
    while (len > 0 && (*s == ' ' || *s == '\t' || *s == '\r')) {
        s++;
        len--;
    }
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r')) len--;
    *p = s;
    *n = len;
}

static void syn_set_field(const char **field, const char *value, size_t len) {
    char *copy = syn_strdup_len(value, len);
    if (!copy) return;
    free((void *)*field);
    *field = copy;
}

static int syn_append_words(const char **field, const char *value, size_t len) {
    size_t i = 0;
    while (i < len) {
        size_t start;
        while (i < len && (value[i] == ' ' || value[i] == '\t' || value[i] == ',')) i++;
        start = i;
        while (i < len && value[i] != ' ' && value[i] != '\t' && value[i] != ',') i++;
        if (i > start && syn_append_field(field, value + start, i - start, NULL) != 0) return -1;
    }
    return 0;
}

static int syn_append_words_spaced(const char **field, const char *value, size_t len) {
    /* Comment markers / alias words keep their own characters and are split on
     * commas only, so "--" and "//" are one marker each. */
    size_t i = 0;
    while (i < len) {
        size_t start;
        while (i < len && (value[i] == ',' || value[i] == ' ' || value[i] == '\t')) i++;
        start = i;
        while (i < len && value[i] != ',' && value[i] != ' ' && value[i] != '\t') i++;
        if (i > start && syn_append_field(field, value + start, i - start, NULL) != 0) return -1;
    }
    return 0;
}

/* base + " " + own, or a copy of whichever exists. Returns NULL on allocation
 * failure. */
static const char *syn_join_front(const char *base, const char *own) {
    size_t blen = base ? strlen(base) : 0;
    size_t olen = own ? strlen(own) : 0;
    size_t need = blen + (blen && olen ? 1 : 0) + olen + 1;
    char *out;
    if (!base && !own) return NULL;
    out = (char *)malloc(need);
    if (!out) return NULL;
    if (blen) memcpy(out, base, blen);
    if (blen && olen) out[blen] = ' ';
    if (olen) memcpy(out + blen + (blen ? 1 : 0), own, olen);
    out[need - 1] = '\0';
    return out;
}

static void syn_copy_from(yamd_syntax_definition *to, const yamd_syntax_definition *from) {
    const char *base;
    /* The extended language contributes its rules first, the user's own words
     * follow so the custom definition can add to C without repeating it. */
    base = syn_join_front(from->keywords, to->keywords);
    free((void *)to->keywords);
    to->keywords = base;
    base = syn_join_front(from->literals, to->literals);
    free((void *)to->literals);
    to->literals = base;
    base = syn_join_front(from->types, to->types);
    free((void *)to->types);
    to->types = base;
    base = syn_join_front(from->line_comments, to->line_comments);
    free((void *)to->line_comments);
    to->line_comments = base;
    if (!to->aliases && from->aliases) to->aliases = syn_strdup(from->aliases);
    {
        int i;
        for (i = 0; i < from->block_count && to->block_count < SYN_MAX_BLOCK_COMMENTS; i++) {
            if (i < to->block_count) continue;
            to->block_start[to->block_count] = syn_strdup(from->block_start[i]);
            to->block_end[to->block_count] = syn_strdup(from->block_end[i]);
            if (!to->block_start[to->block_count] || !to->block_end[to->block_count]) break;
            to->block_count++;
        }
    }
    to->flags |= from->flags;
    to->plain = from->plain;
}

static void syn_apply_flag(yamd_syntax_definition *def, const char *value, size_t len) {
    if (syn_list_has(value, len, "ci", 2, 1)) def->flags |= SYN_F_CI;
    if (syn_list_has(value, len, "triple", 6, 1)) def->flags |= SYN_F_TRIPLE;
    if (syn_list_has(value, len, "backtick", 8, 1)) def->flags |= SYN_F_BACKTICK;
    if (syn_list_has(value, len, "prop_colon", 10, 1)) def->flags |= SYN_F_PROP_COLON;
    if (syn_list_has(value, len, "php_tag", 7, 1)) def->flags |= SYN_F_PHP;
    if (syn_list_has(value, len, "hash_word", 9, 1)) def->flags |= SYN_F_HASH_WORD;
    if (syn_list_has(value, len, "template", 8, 1)) def->flags |= SYN_F_TEMPLATE;
    if (syn_list_has(value, len, "nested_comment", 14, 1)) def->flags |= SYN_F_NESTED_COMMENT;
    if (syn_list_has(value, len, "fstring", 7, 1)) def->flags |= SYN_F_FSTRING;
    if (syn_list_has(value, len, "hash_interp", 11, 1)) def->flags |= SYN_F_HASH_INTERP;
}

const yamd_syntax_definition *yamd_syntax_define(const char *text, size_t len) {
    yamd_syntax_definition *def;
    char *extends_name = NULL;
    size_t pos = 0;
    int ok = 1;

    if (!text || len == 0) return NULL;
    def = (yamd_syntax_definition *)calloc(1, sizeof *def);
    if (!def) return NULL;

    /* First pass: name/extends need to be known before fields so inherited
     * fields are not mistaken for user fields; parse rows in order, defer
     * extends copying until the end but remember which fields were set. We
     * simply gather into temporary fields and then apply extends only for
     * fields still empty. Name itself is required. */
    while (pos < len) {
        size_t line_start = pos, line_end = pos;
        const char *line, *colon;
        size_t llen;
        int key_len = 0;
        const char *value;
        size_t vlen;

        while (line_end < len && text[line_end] != '\n' && text[line_end] != '\r') line_end++;
        line = text + line_start;
        llen = line_end - line_start;
        pos = line_end;
        if (pos < len) {
            if (text[pos] == '\r') {
                pos++;
                if (pos < len && text[pos] == '\n') pos++;
            } else {
                pos++;
            }
        }
        syn_trim(&line, &llen);
        if (llen == 0 || line[0] == '#') continue;

        /* key ends at ':' or '='; also accept whitespace separator. */
        colon = NULL;
        {
            size_t i;
            for (i = 0; i < llen; i++) {
                if (line[i] == ':' || line[i] == '=') {
                    colon = line + i;
                    key_len = (int)i;
                    break;
                }
                if (line[i] == ' ' || line[i] == '\t') {
                    colon = line + i;
                    key_len = (int)i;
                    break;
                }
            }
        }
        if (!colon) continue;
        while (key_len > 0 && (line[key_len - 1] == ' ' || line[key_len - 1] == '\t')) key_len--;
        value = colon + 1;
        vlen = (size_t)(line + llen - value);
        syn_trim(&value, &vlen);

        if (syn_ci_equal(line, (size_t)key_len, "name", 4)) {
            syn_set_field(&def->name, value, vlen);
        } else if (syn_ci_equal(line, (size_t)key_len, "alias", 5) ||
                   syn_ci_equal(line, (size_t)key_len, "aliases", 7)) {
            if (syn_append_words(&def->aliases, value, vlen) != 0) ok = 0;
        } else if (syn_ci_equal(line, (size_t)key_len, "keyword", 7) ||
                   syn_ci_equal(line, (size_t)key_len, "keywords", 8)) {
            if (syn_append_words(&def->keywords, value, vlen) != 0) ok = 0;
        } else if (syn_ci_equal(line, (size_t)key_len, "literal", 7) ||
                   syn_ci_equal(line, (size_t)key_len, "literals", 8)) {
            if (syn_append_words(&def->literals, value, vlen) != 0) ok = 0;
        } else if (syn_ci_equal(line, (size_t)key_len, "type", 4) ||
                   syn_ci_equal(line, (size_t)key_len, "types", 5)) {
            if (syn_append_words(&def->types, value, vlen) != 0) ok = 0;
        } else if (syn_ci_equal(line, (size_t)key_len, "line_comment", 12) ||
                   syn_ci_equal(line, (size_t)key_len, "line_comments", 13)) {
            if (syn_append_words_spaced(&def->line_comments, value, vlen) != 0) ok = 0;
        } else if (syn_ci_equal(line, (size_t)key_len, "block_comment", 13)) {
            /* Two whitespace-separated tokens: start and end. */
            size_t i = 0, s0 = 0, n0 = 0, s1 = 0, n1 = 0;
            while (i < vlen && value[i] != ' ' && value[i] != '\t') i++;
            s0 = 0;
            n0 = i;
            while (i < vlen && (value[i] == ' ' || value[i] == '\t')) i++;
            s1 = i;
            while (i < vlen && value[i] != ' ' && value[i] != '\t') i++;
            n1 = i - s1;
            if (n0 == 0 || n1 == 0 || def->block_count >= SYN_MAX_BLOCK_COMMENTS) {
                ok = 0;
            } else {
                def->block_start[def->block_count] = syn_strdup_len(value + s0, n0);
                def->block_end[def->block_count] = syn_strdup_len(value + s1, n1);
                if (!def->block_start[def->block_count] || !def->block_end[def->block_count])
                    ok = 0;
                else
                    def->block_count++;
            }
        } else if (syn_ci_equal(line, (size_t)key_len, "flags", 5)) {
            syn_apply_flag(def, value, vlen);
        } else if (syn_ci_equal(line, (size_t)key_len, "extends", 7)) {
            free(extends_name);
            extends_name = syn_strdup_len(value, vlen);
        }
    }

    if (!ok || !def->name || !def->name[0]) {
        free(extends_name);
        syn_free_def(def);
        return NULL;
    }
    if (extends_name) {
        const yamd_syntax_definition *base = yamd_syntax_lookup(extends_name, strlen(extends_name));
        if (base) syn_copy_from(def, base);
        free(extends_name);
    }

    {
        syn_user_node *node = (syn_user_node *)calloc(1, sizeof *node);
        if (!node) {
            syn_free_def(def);
            return NULL;
        }
        node->def = def;
        if (g_user_tail)
            g_user_tail->next = node;
        else
            g_user_head = node;
        g_user_tail = node;
    }
    return def;
}

const yamd_syntax_definition *yamd_syntax_load_file(const char *path) {
    FILE *f = NULL;
    long size;
    char *buf;
    size_t got;
    const yamd_syntax_definition *def;

    if (!path) return NULL;
    f = yamd_path_fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size < 0 || size > 4 * 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    buf[got] = '\0';
    def = yamd_syntax_define(buf, got);
    free(buf);
    return def;
}

static int syn_cmp_names(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

int yamd_syntax_load_dir(const char *dir) {
    int loaded = 0;
#if defined(_WIN32)
    char pattern[1200], name[1024];
    void *find;
    int is_dir = 0;
    char **names = NULL;
    int count = 0, cap = 0, i;

    if (!dir || !dir[0]) return 0;
    snprintf(pattern, sizeof pattern, "%s\\*.lang", dir);
    find = yamd_path_find_first(pattern, name, sizeof name, &is_dir);
    if (!find) return 0;
    do {
        size_t n = strlen(name);
        char *copy;
        if (is_dir) continue;
        if (n < 5 || !syn_ci_equal(name + n - 5, 5, ".lang", 5)) continue;
        copy = syn_strdup(name);
        if (!copy) continue;
        if (count == cap) {
            int nc = cap ? cap * 2 : 16;
            char **nn = (char **)realloc(names, (size_t)nc * sizeof *names);
            if (!nn) {
                free(copy);
                break;
            }
            names = nn;
            cap = nc;
        }
        names[count++] = copy;
    } while (yamd_path_find_next(find, name, sizeof name, &is_dir));
    yamd_path_find_close(find);
    if (count > 1) qsort(names, (size_t)count, sizeof *names, syn_cmp_names);
    for (i = 0; i < count; i++) {
        char path[1400];
        snprintf(path, sizeof path, "%s\\%s", dir, names[i]);
        if (yamd_syntax_load_file(path)) loaded++;
        free(names[i]);
    }
    free(names);
#else
    DIR *d;
    struct dirent *ent;
    char **names = NULL;
    int count = 0, cap = 0, i;

    if (!dir || !dir[0]) return 0;
    d = opendir(dir);
    if (!d) return 0;
    while ((ent = readdir(d)) != NULL) {
        size_t n = strlen(ent->d_name);
        char *copy;
        if (n < 5 || !syn_ci_equal(ent->d_name + n - 5, 5, ".lang", 5)) continue;
        copy = syn_strdup(ent->d_name);
        if (!copy) continue;
        if (count == cap) {
            int nc = cap ? cap * 2 : 16;
            char **nn = (char **)realloc(names, (size_t)nc * sizeof *names);
            if (!nn) {
                free(copy);
                break;
            }
            names = nn;
            cap = nc;
        }
        names[count++] = copy;
    }
    closedir(d);
    if (count > 1) qsort(names, (size_t)count, sizeof *names, syn_cmp_names);
    for (i = 0; i < count; i++) {
        char path[1400];
        snprintf(path, sizeof path, "%s/%s", dir, names[i]);
        if (yamd_syntax_load_file(path)) loaded++;
        free(names[i]);
    }
    free(names);
#endif
    return loaded;
}

/* ---- token helpers ------------------------------------------------------- */

void yamd_syntax_tokens_init(yamd_syntax_tokens *tokens) {
    if (!tokens) return;
    memset(tokens, 0, sizeof *tokens);
}

void yamd_syntax_tokens_free(yamd_syntax_tokens *tokens) {
    if (!tokens) return;
    free(tokens->items);
    tokens->items = NULL;
    tokens->count = 0;
    tokens->cap = 0;
}

void yamd_syntax_state_init(yamd_syntax_state *state) {
    if (!state) return;
    memset(state, 0, sizeof *state);
}

static int syn_push(yamd_syntax_tokens *out, size_t start, size_t len, yamd_syntax_kind kind) {
    yamd_syntax_span *last;
    if (len == 0) return 0;
    if (out->count > 0) {
        last = &out->items[out->count - 1];
        if (last->kind == kind && last->start + last->len == start) {
            last->len += len;
            return 0;
        }
    }
    if (out->count == out->cap) {
        int nc = out->cap ? out->cap * 2 : 16;
        yamd_syntax_span *items =
            (yamd_syntax_span *)realloc(out->items, (size_t)nc * sizeof *items);
        if (!items) return -1;
        out->items = items;
        out->cap = nc;
    }
    out->items[out->count].start = start;
    out->items[out->count].len = len;
    out->items[out->count].kind = kind;
    out->count++;
    return 0;
}

static int syn_match_at(const char *s, size_t len, size_t at, const char *word) {
    size_t n = word ? strlen(word) : 0;
    return n > 0 && at + n <= len && memcmp(s + at, word, n) == 0;
}

static int syn_is_ident_start(unsigned char c, unsigned flags) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' || c == '@')
        return 1;
    if (c >= 0x80) return 1;
    if (flags & SYN_F_HASH_WORD) return c == '#';
    return 0;
}

static int syn_is_ident_char(unsigned char c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
        c == '_' || c == '$' || c == '@')
        return 1;
    return c >= 0x80;
}

/* The next line comment marker that starts exactly at `at`, or 0. */
static size_t syn_line_comment_at(const yamd_syntax_definition *def, const char *s, size_t len,
                                  size_t at) {
    const char *p = def->line_comments;
    size_t best = 0;
    if (!p) return 0;
    while (*p) {
        const char *start;
        size_t n;
        while (*p == ' ') p++;
        if (!*p) break;
        start = p;
        while (*p && *p != ' ') p++;
        n = (size_t)(p - start);
        if (n && at + n <= len && memcmp(s + at, start, n) == 0) {
            if (n > best) best = n;
        }
    }
    return best;
}

static size_t syn_block_start_at(const yamd_syntax_definition *def, const char *s, size_t len,
                                 size_t at) {
    int i;
    size_t best = 0;
    for (i = 0; i < def->block_count; i++) {
        size_t n = strlen(def->block_start[i]);
        if (at + n <= len && memcmp(s + at, def->block_start[i], n) == 0 && n > best)
            best = n;
    }
    return best;
}

static int syn_block_ends_at(const yamd_syntax_definition *def, const char *s, size_t len, size_t at,
                             size_t *n_out) {
    int i;
    size_t best = 0;
    for (i = 0; i < def->block_count; i++) {
        size_t n = strlen(def->block_end[i]);
        if (at + n <= len && memcmp(s + at, def->block_end[i], n) == 0 && n > best)
            best = n;
    }
    if (best && n_out) *n_out = best;
    return best != 0;
}

static size_t syn_consume_number(const char *s, size_t len, size_t at) {
    size_t i = at;
    if (i < len && s[i] == '0' && i + 1 < len &&
        (s[i + 1] == 'x' || s[i + 1] == 'X' || s[i + 1] == 'b' || s[i + 1] == 'B' ||
         s[i + 1] == 'o' || s[i + 1] == 'O')) {
        i += 2;
        while (i < len && ((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f') ||
                           (s[i] >= 'A' && s[i] <= 'F') || s[i] == '_'))
            i++;
        while (i < len && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') ||
                           s[i] == '_'))
            i++;
        return i - at;
    }
    while (i < len && ((s[i] >= '0' && s[i] <= '9') || s[i] == '_')) i++;
    if (i < len && s[i] == '.' && i + 1 < len && s[i + 1] >= '0' && s[i + 1] <= '9') {
        i++;
        while (i < len && ((s[i] >= '0' && s[i] <= '9') || s[i] == '_')) i++;
    }
    if (i < len && (s[i] == 'e' || s[i] == 'E') && i + 1 < len &&
        ((s[i + 1] >= '0' && s[i + 1] <= '9') || s[i + 1] == '+' || s[i + 1] == '-')) {
        i++;
        if (i < len && (s[i] == '+' || s[i] == '-')) i++;
        while (i < len && ((s[i] >= '0' && s[i] <= '9') || s[i] == '_')) i++;
    }
    while (i < len && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') ||
                       s[i] == '_'))
        i++;
    return i - at;
}

/* Scans one line of markup: comments, tags, attributes, quoted values, and
 * the embedded JavaScript/CSS body of a <script>/<style> element. */
static int syn_scan_code(const yamd_syntax_definition *def, const char *s, size_t start,
                         size_t end, yamd_syntax_state *st, yamd_syntax_tokens *out);

static int syn_ci_word_at(const char *s, size_t len, size_t at, const char *word) {
    size_t n = strlen(word), i;
    if (at + n > len) return 0;
    for (i = 0; i < n; i++)
        if (syn_ascii_lower((unsigned char)s[at + i]) != word[i]) return 0;
    return 1;
}

/* HTML MIME comparison for a script/style `type` attribute: case-insensitive
 * name, optional whitespace, optional `;charset=...` parameters. */
static int syn_mime_equal(const char *v, size_t len, const char *mime) {
    size_t i = 0, n = strlen(mime);
    while (i < len && (v[i] == ' ' || v[i] == '\t')) i++;
    if (len - i >= n && syn_ci_equal(v + i, n, mime, n)) {
        size_t k = i + n;
        while (k < len && (v[k] == ' ' || v[k] == '\t')) k++;
        return k == len || v[k] == ';';
    }
    return 0;
}

static int syn_mime_is_script(const char *v, size_t len) {
    size_t i = 0;
    while (i < len && (v[i] == ' ' || v[i] == '\t')) i++;
    if (i == len) return 1;
    return syn_mime_equal(v, len, "text/javascript") ||
           syn_mime_equal(v, len, "application/javascript") ||
           syn_mime_equal(v, len, "text/ecmascript") ||
           syn_mime_equal(v, len, "application/ecmascript") ||
           syn_mime_equal(v, len, "module");
}

static int syn_mime_is_css(const char *v, size_t len) {
    size_t i = 0;
    while (i < len && (v[i] == ' ' || v[i] == '\t')) i++;
    if (i == len) return 1;
    return syn_mime_equal(v, len, "text/css");
}

/* Finds the `</script` / `</style` closing tag for an embedded body starting at
 * `from`; returns its offset, or `len` when the body runs to the line end. */
static size_t syn_embed_close_at(const char *s, size_t len, size_t from, unsigned embed) {
    const char *name = (embed == 1 || embed == 3) ? "script" : "style";
    size_t n = strlen(name), i;
    for (i = from; i + 2 + n <= len; i++) {
        if (s[i] == '<' && s[i + 1] == '/' && syn_ci_word_at(s, len, i + 2, name)) {
            size_t k = i + 2 + n;
            if (k >= len || s[k] == '>' || s[k] == ' ' || s[k] == '\t' || s[k] == '\r' ||
                s[k] == '\n')
                return i;
        }
    }
    return len;
}

static void syn_embed_reset(yamd_syntax_state *st) {
    st->block_comment = 0;
    st->triple = 0;
    st->quote = 0;
    st->depth = 0;
    st->template_depth = 0;
    st->template_stack_n = 0;
    st->fstring = 0;
}

static int syn_scan_markup_line(const yamd_syntax_definition *def, const char *s, size_t len,
                                yamd_syntax_state *state, yamd_syntax_tokens *out) {
    yamd_syntax_state st = *state;
    size_t i = 0;
    (void)def;
    while (i < len) {
        if (st.embed) {
            size_t close = syn_embed_close_at(s, len, i, st.embed);
            if (close > i) {
                if (st.embed == 3 || st.embed == 4) {
                    /* Unsupported MIME type: keep the body opaque plain text
                     * until the matching closing tag. */
                    if (syn_push(out, i, close - i, YAMD_SYNTAX_TEXT) != 0) return -1;
                } else {
                    const yamd_syntax_definition *inner = yamd_syntax_lookup(
                        st.embed == 1 ? "javascript" : "css", st.embed == 1 ? 10 : 3);
                    if (inner) {
                        if (syn_scan_code(inner, s, i, close, &st, out) != 0) return -1;
                    } else if (syn_push(out, i, close - i, YAMD_SYNTAX_TEXT) != 0) {
                        return -1;
                    }
                }
                i = close;
            }
            if (close < len && close == i) {
                /* The closing tag ends the body; forget the embedded scanner's
                 * state and let the markup path parse the tag itself. */
                st.embed = 0;
                syn_embed_reset(&st);
            }
            continue;
        }
        if (st.in_tag) {
            if (s[i] == '>') {
                unsigned want = st.tag_embed;
                unsigned mime = st.tag_mime;
                int self_close = i > 0 && s[i - 1] == '/';
                st.in_tag = 0;
                st.tag_name = 0;
                st.tag_embed = 0;
                st.tag_attr_type = 0;
                st.tag_mime = 0;
                if (syn_push(out, i, 1, YAMD_SYNTAX_TEXT) != 0) return -1;
                if (want && !self_close) {
                    st.embed = mime ? (want == 1 ? 3u : 4u) : want;
                    syn_embed_reset(&st);
                }
                i++;
                continue;
            }
            if (s[i] == ' ' || s[i] == '\t' || s[i] == '\n') {
                if (syn_push(out, i, 1, YAMD_SYNTAX_TEXT) != 0) return -1;
                i++;
                continue;
            }
            if (s[i] == '"' || s[i] == '\'') {
                char q = s[i];
                size_t j = i + 1;
                while (j < len && s[j] != q) {
                    if (s[j] == '\\' && j + 1 < len) j++;
                    j++;
                }
                if (j < len) j++;
                if (st.tag_attr_type) {
                    size_t ve = (j > i && s[j - 1] == q) ? j - 1 : j;
                    int ok = st.tag_embed == 2 ? syn_mime_is_css(s + i + 1, ve - i - 1)
                                               : syn_mime_is_script(s + i + 1, ve - i - 1);
                    st.tag_mime = ok ? 0u : 1u;
                    st.tag_attr_type = 0;
                }
                if (syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;
                i = j;
                st.tag_name = 0;
                continue;
            }
            if (st.tag_name) {
                size_t j = i;
                while (j < len && s[j] != '>' && s[j] != ' ' && s[j] != '\t' && s[j] != '/' &&
                       s[j] != '"' && s[j] != '\'')
                    j++;
                if (j == i) j++;
                if (syn_push(out, i, j - i, YAMD_SYNTAX_KEYWORD) != 0) return -1;
                i = j;
                st.tag_name = 0;
                continue;
            }
            {
                size_t j = i;
                while (j < len && s[j] != '=' && s[j] != ' ' && s[j] != '\t' && s[j] != '>' &&
                       s[j] != '/' && s[j] != '"' && s[j] != '\'')
                    j++;
                if (j == i) {
                    /* `=` and `/` between attributes are punctuation, not an
                     * attribute name; pushing them as TYPE would merge with
                     * the neighbouring name ("class=") into one token. */
                    if (syn_push(out, i, 1, YAMD_SYNTAX_TEXT) != 0) return -1;
                    i++;
                    continue;
                }
                if (syn_push(out, i, j - i, YAMD_SYNTAX_TYPE) != 0) return -1;
                st.tag_attr_type =
                    (j - i == 4 && syn_ci_word_at(s, len, i, "type")) ? 1u : 0u;
                i = j;
                continue;
            }
        }
        if (syn_match_at(s, len, i, "<!--")) {
            size_t j = i + 4;
            while (j + 2 < len && !(s[j] == '-' && s[j + 1] == '-' && s[j + 2] == '>')) j++;
            if (j + 2 < len) j += 3;
            else j = len;
            if (syn_push(out, i, j - i, YAMD_SYNTAX_COMMENT) != 0) return -1;
            i = j;
            continue;
        }
        if (s[i] == '<' && i + 1 < len &&
            (s[i + 1] == '/' || s[i + 1] == '!' || s[i + 1] == '?' ||
             (s[i + 1] >= 'a' && s[i + 1] <= 'z') || (s[i + 1] >= 'A' && s[i + 1] <= 'Z'))) {
            size_t j = i + 1;
            size_t a, name_start;
            unsigned want = 0;
            int closing = s[j] == '/';
            if (s[j] == '/' || s[j] == '!' || s[j] == '?') j++;
            name_start = j;
            a = j;
            while (j < len && s[j] != '>' && s[j] != ' ' && s[j] != '\t' && s[j] != '/') j++;
            if (j > a) {
                size_t nlen = j - name_start;
                if (!closing && s[i + 1] != '!' && s[i + 1] != '?') {
                    if (nlen == 6 && syn_ci_word_at(s, len, name_start, "script")) want = 1;
                    else if (nlen == 5 && syn_ci_word_at(s, len, name_start, "style")) want = 2;
                }
                if (syn_push(out, i, name_start - i, YAMD_SYNTAX_TEXT) != 0) return -1;
                if (syn_push(out, name_start, nlen, YAMD_SYNTAX_KEYWORD) != 0) return -1;
                st.in_tag = 1;
                st.tag_name = 0;
                st.tag_embed = want;
                i = j;
                continue;
            }
        }
        {
            size_t j = i + 1;
            while (j < len && s[j] != '<') j++;
            if (syn_push(out, i, j - i, YAMD_SYNTAX_TEXT) != 0) return -1;
            i = j;
        }
    }
    *state = st;
    return 0;
}

/* Markdown: heading lines, fences, list markers and inline code. */
static int syn_scan_markdown(const char *s, size_t len, yamd_syntax_state *state,
                             yamd_syntax_tokens *out, int line_start) {
    size_t i = 0, a;
    (void)state;
    a = 0;
    while (a < len && (s[a] == ' ' || s[a] == '\t')) a++;
    if (line_start && a < len && s[a] == '#') {
        size_t j = a;
        while (j < len && s[j] == '#') j++;
        if (j < len && s[j] == ' ') {
            if (syn_push(out, 0, j, YAMD_SYNTAX_KEYWORD) != 0) return -1;
            if (j < len && syn_push(out, j, len - j, YAMD_SYNTAX_KEYWORD) != 0) return -1;
            return 0;
        }
    }
    if (line_start && a + 2 < len && s[a] == '`' && s[a + 1] == '`' && s[a + 2] == '`') {
        return syn_push(out, 0, len, YAMD_SYNTAX_KEYWORD);
    }
    if (line_start && a + 1 < len && (s[a] == '-' || s[a] == '*' || s[a] == '+') &&
        s[a + 1] == ' ') {
        if (syn_push(out, 0, a + 1, YAMD_SYNTAX_KEYWORD) != 0) return -1;
        i = a + 1;
    }
    while (i < len) {
        if (s[i] == '`') {
            size_t j = i + 1;
            while (j < len && s[j] != '`') j++;
            if (j < len) j++;
            if (syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;
            i = j;
            continue;
        }
        {
            size_t j = i + 1;
            while (j < len && s[j] != '`') j++;
            if (syn_push(out, i, j - i, YAMD_SYNTAX_TEXT) != 0) return -1;
            i = j;
        }
    }
    return 0;
}

/* Saves the outer interpolated string's state before a nested template,
 * f-string or Ruby string starts inside its interpolation expression. */
static void syn_push_interp_frame(yamd_syntax_state *st) {
    if (st->template_stack_n < 8) {
        int n = (int)st->template_stack_n++;
        st->template_stack[n] = st->template_depth;
        st->quote_stack[n] = st->quote;
        st->fstring_stack[n] = st->fstring;
    }
}

/* Closes the innermost interpolated text: returns to the enclosing
 * interpolation expression when there is one, otherwise to ordinary code. */
static void syn_pop_interp_frame(yamd_syntax_state *st) {
    if (st->template_stack_n > 0) {
        int n = --st->template_stack_n;
        st->template_depth = st->template_stack[n];
        st->quote = st->quote_stack[n];
        st->fstring = st->fstring_stack[n];
    } else {
        st->quote = 0;
        st->fstring = 0;
        st->template_depth = 0;
    }
}

/* Scans template-literal text from `*pos` (either just after the opening
 * backtick or where a previous interpolation ended). Emits STRING runs and
 * `${` as TEXT; a closing backtick returns to the enclosing interpolation (if
 * this template was opened inside one) or to ordinary code. */
static int syn_scan_template_body(const char *s, size_t end, size_t *pos,
                                  yamd_syntax_state *st, yamd_syntax_tokens *out) {
    size_t i = *pos, j = i;
    while (j < end) {
        if (s[j] == '\\' && j + 1 < end) {
            j += 2;
            continue;
        }
        if (s[j] == '`') {
            if (j + 1 > i && syn_push(out, i, j + 1 - i, YAMD_SYNTAX_STRING) != 0) return -1;
            syn_pop_interp_frame(st);
            *pos = j + 1;
            return 0;
        }
        if (s[j] == '$' && j + 1 < end && s[j + 1] == '{') {
            if (j > i && syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;
            if (syn_push(out, j, 2, YAMD_SYNTAX_TEXT) != 0) return -1;
            st->quote = '`';
            st->fstring = 0;
            st->template_depth = 1;
            *pos = j + 2;
            return 0;
        }
        j++;
    }
    if (end > i && syn_push(out, i, end - i, YAMD_SYNTAX_STRING) != 0) return -1;
    st->quote = '`';
    st->fstring = 0;
    st->template_depth = 0;
    *pos = end;
    return 0;
}

/* Scans Python f-string text from `*pos`. `{` starts an interpolation unless
 * doubled (`{{`); `}}` is an escaped brace. A single-quoted f-string ends at
 * the line end when unclosed, a triple-quoted one continues on the next line. */
static int syn_scan_fstring_body(const char *s, size_t end, size_t *pos,
                                 yamd_syntax_state *st, yamd_syntax_tokens *out) {
    size_t i = *pos, j = i;
    char q = (char)st->quote;
    size_t term = st->fstring == 2 ? 3 : 1;
    while (j < end) {
        if (s[j] == '\\' && j + 1 < end) {
            j += 2;
            continue;
        }
        if (term == 3) {
            if (j + 3 <= end && s[j] == q && s[j + 1] == q && s[j + 2] == q) {
                if (j + 3 > i && syn_push(out, i, j + 3 - i, YAMD_SYNTAX_STRING) != 0)
                    return -1;
                syn_pop_interp_frame(st);
                *pos = j + 3;
                return 0;
            }
        } else if (s[j] == q) {
            if (j + 1 > i && syn_push(out, i, j + 1 - i, YAMD_SYNTAX_STRING) != 0) return -1;
            syn_pop_interp_frame(st);
            *pos = j + 1;
            return 0;
        }
        if (s[j] == '{') {
            if (j + 1 < end && s[j + 1] == '{') {
                j += 2;
                continue;
            }
            if (j > i && syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;
            if (syn_push(out, j, 1, YAMD_SYNTAX_TEXT) != 0) return -1;
            st->template_depth = 1;
            *pos = j + 1;
            return 0;
        }
        if (s[j] == '}' && j + 1 < end && s[j + 1] == '}') {
            j += 2;
            continue;
        }
        j++;
    }
    if (end > i && syn_push(out, i, end - i, YAMD_SYNTAX_STRING) != 0) return -1;
    if (st->fstring == 2) {
        st->quote = (unsigned char)q;
        st->template_depth = 0;
    } else {
        st->quote = 0;
        st->fstring = 0;
        st->template_depth = 0;
    }
    *pos = end;
    return 0;
}

/* Scans a Ruby double-quoted string's text from `*pos`; `#{` starts an
 * interpolation, and the string may continue across lines. */
static int syn_scan_ruby_body(const char *s, size_t end, size_t *pos,
                              yamd_syntax_state *st, yamd_syntax_tokens *out) {
    size_t i = *pos, j = i;
    while (j < end) {
        if (s[j] == '\\' && j + 1 < end) {
            j += 2;
            continue;
        }
        if (s[j] == '"') {
            if (j + 1 > i && syn_push(out, i, j + 1 - i, YAMD_SYNTAX_STRING) != 0) return -1;
            syn_pop_interp_frame(st);
            *pos = j + 1;
            return 0;
        }
        if (s[j] == '#' && j + 1 < end && s[j + 1] == '{') {
            if (j > i && syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;
            if (syn_push(out, j, 2, YAMD_SYNTAX_TEXT) != 0) return -1;
            st->template_depth = 1;
            *pos = j + 2;
            return 0;
        }
        j++;
    }
    if (end > i && syn_push(out, i, end - i, YAMD_SYNTAX_STRING) != 0) return -1;
    st->quote = '"';
    st->fstring = 3;
    st->template_depth = 0;
    *pos = end;
    return 0;
}

static int syn_scan_code(const yamd_syntax_definition *def, const char *s, size_t start,
                         size_t end, yamd_syntax_state *st, yamd_syntax_tokens *out) {
    size_t i = start;

    while (i < end) {
        /* Continue a block comment across the line break. A nested comment
         * keeps a depth count; a plain one closes on the first end marker. */
        if (st->block_comment) {
            unsigned depth = st->block_comment;
            int nested = (def->flags & SYN_F_NESTED_COMMENT) != 0;
            size_t j = i;
            int closed = 0;
            while (j < end) {
                if (nested) {
                    size_t open_len = syn_block_start_at(def, s, end, j);
                    if (open_len) {
                        depth++;
                        j += open_len;
                        continue;
                    }
                }
                {
                    size_t close_len = 0;
                    if (syn_block_ends_at(def, s, end, j, &close_len)) {
                        depth--;
                        j += close_len;
                        if (depth == 0) {
                            closed = 1;
                            break;
                        }
                        continue;
                    }
                }
                j++;
            }
            if (!closed) j = end;
            if (syn_push(out, i, j - i, YAMD_SYNTAX_COMMENT) != 0) return -1;
            i = j;
            st->block_comment = closed ? 0 : depth;
            continue;
        }
        /* Continue a multiline triple-quoted string. */
        if (st->triple) {
            const char *term = st->triple == 1 ? "\"\"\"" : "'''";
            size_t j = i, n = 3;
            int closed = 0;
            while (j < end) {
                if (j + n <= end && memcmp(s + j, term, n) == 0) {
                    j += n;
                    closed = 1;
                    break;
                }
                if (s[j] == '\\' && j + 1 < end) {
                    j += 2;
                    continue;
                }
                j++;
            }
            if (!closed) j = end;
            if (syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;
            i = j;
            if (closed) st->triple = 0;
            continue;
        }
        /* Continue an interpolated string's text (outside its interpolation
         * expression). */
        if (st->template_depth == 0 && st->fstring == 3) {
            size_t pos = i;
            if (syn_scan_ruby_body(s, end, &pos, st, out) != 0) return -1;
            i = pos;
            continue;
        }
        if (st->template_depth == 0 && (st->fstring == 1 || st->fstring == 2)) {
            size_t pos = i;
            if (syn_scan_fstring_body(s, end, &pos, st, out) != 0) return -1;
            i = pos;
            continue;
        }
        /* Continue a template literal's text (outside any `${...}`). */
        if (st->quote == '`' && (def->flags & SYN_F_TEMPLATE) && st->template_depth == 0) {
            size_t pos = i;
            if (syn_scan_template_body(s, end, &pos, st, out) != 0) return -1;
            i = pos;
            continue;
        }
        /* Continue a multiline raw/template string (backtick or other quote),
         * except while inside an interpolation expression, which is scanned as
         * ordinary code. */
        if (st->quote && !st->fstring && !((def->flags & SYN_F_TEMPLATE) && st->quote == '`')) {
            char q = (char)st->quote;
            size_t j = i;
            int closed = 0;
            while (j < end) {
                if (s[j] == '\\' && j + 1 < end) {
                    j += 2;
                    continue;
                }
                if (s[j] == q) {
                    j++;
                    closed = 1;
                    break;
                }
                j++;
            }
            if (!closed) j = end;
            if (syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;
            i = j;
            if (closed) st->quote = 0;
            continue;
        }

        /* Block comment start. */
        {
            size_t open_len = syn_block_start_at(def, s, end, i);
            if (open_len) {
                int nested = (def->flags & SYN_F_NESTED_COMMENT) != 0;
                unsigned depth = 1;
                size_t j = i + open_len;
                int closed = 0;
                while (j < end) {
                    if (nested) {
                        size_t ol = syn_block_start_at(def, s, end, j);
                        if (ol) {
                            depth++;
                            j += ol;
                            continue;
                        }
                    }
                    {
                        size_t cl = 0;
                        if (syn_block_ends_at(def, s, end, j, &cl)) {
                            depth--;
                            j += cl;
                            if (depth == 0) {
                                closed = 1;
                                break;
                            }
                            continue;
                        }
                    }
                    j++;
                }
                if (!closed) j = end;
                if (syn_push(out, i, j - i, YAMD_SYNTAX_COMMENT) != 0) return -1;
                i = j;
                if (!closed) st->block_comment = depth;
                continue;
            }
        }
        /* PHP tags. */
        if ((def->flags & SYN_F_PHP) &&
            (syn_match_at(s, end, i, "<?php") || syn_match_at(s, end, i, "<?=") ||
             syn_match_at(s, end, i, "?>"))) {
            size_t n = syn_match_at(s, end, i, "<?php") ? 5
                       : syn_match_at(s, end, i, "<?=") ? 3
                                                         : 2;
            if (syn_push(out, i, n, YAMD_SYNTAX_KEYWORD) != 0) return -1;
            i += n;
            continue;
        }
        /* Line comment. */
        {
            size_t lc = syn_line_comment_at(def, s, end, i);
            if (lc) {
                if (syn_push(out, i, end - i, YAMD_SYNTAX_COMMENT) != 0) return -1;
                i = end;
                break;
            }
        }
        /* C preprocessor directive word (#include/#define). */
        if ((def->flags & SYN_F_HASH_WORD) && s[i] == '#' && i + 1 < end &&
            ((s[i + 1] >= 'a' && s[i + 1] <= 'z') ||
             (s[i + 1] >= 'A' && s[i + 1] <= 'Z'))) {
            size_t j = i + 1;
            while (j < end && syn_is_ident_char((unsigned char)s[j])) j++;
            if (syn_push(out, i, j - i, YAMD_SYNTAX_KEYWORD) != 0) return -1;
            i = j;
            continue;
        }
        /* Python f-strings: f"...", F'...', rf"...", fr"""...""" etc. */
        if ((def->flags & SYN_F_FSTRING) &&
            (i == start || !syn_is_ident_char((unsigned char)s[i - 1]))) {
            size_t p = i;
            int fpref = 0, raw = 0;
            while (p < end) {
                char c = s[p];
                if (c == 'f' || c == 'F') {
                    if (fpref) break;
                    fpref = 1;
                } else if (c == 'r' || c == 'R') {
                    if (raw) break;
                    raw = 1;
                } else {
                    break;
                }
                p++;
                if (p - i > 2) break;
            }
            if (fpref && p < end && (s[p] == '"' || s[p] == '\'')) {
                char fq = s[p];
                int triple = p + 2 < end && s[p + 1] == fq && s[p + 2] == fq;
                if (triple) {
                    if (syn_push(out, i, p + 3 - i, YAMD_SYNTAX_STRING) != 0) return -1;
                    if (st->template_depth > 0) syn_push_interp_frame(st);
                    st->quote = (unsigned char)fq;
                    st->fstring = 2;
                    st->template_depth = 0;
                    i = p + 3;
                } else {
                    if (syn_push(out, i, p + 1 - i, YAMD_SYNTAX_STRING) != 0) return -1;
                    if (st->template_depth > 0) syn_push_interp_frame(st);
                    st->quote = (unsigned char)fq;
                    st->fstring = 1;
                    st->template_depth = 0;
                    i = p + 1;
                }
                {
                    size_t pos = i;
                    if (syn_scan_fstring_body(s, end, &pos, st, out) != 0) return -1;
                    i = pos;
                }
                continue;
            }
        }
        /* Python triple quotes. */
        if ((def->flags & SYN_F_TRIPLE) &&
            (syn_match_at(s, end, i, "\"\"\"") || syn_match_at(s, end, i, "'''"))) {
            const char *term = s[i] == '"' ? "\"\"\"" : "'''";
            unsigned which = s[i] == '"' ? 1u : 2u;
            size_t j = i + 3;
            int closed = 0;
            while (j < end) {
                if (j + 3 <= end && memcmp(s + j, term, 3) == 0) {
                    j += 3;
                    closed = 1;
                    break;
                }
                if (s[j] == '\\' && j + 1 < end) {
                    j += 2;
                    continue;
                }
                j++;
            }
            if (!closed) j = end;
            if (syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;
            i = j;
            if (!closed) st->triple = which;
            continue;
        }
        /* Strings. */
        if (s[i] == '"' || s[i] == '\'' ||
            ((def->flags & (SYN_F_BACKTICK | SYN_F_TEMPLATE)) && s[i] == '`')) {
            char q = s[i];
            if (q == '`' && (def->flags & SYN_F_TEMPLATE)) {
                /* A template literal (possibly nested inside an outer
                 * template's `${...}` expression). */
                if (st->template_depth > 0) syn_push_interp_frame(st);
                st->quote = '`';
                st->fstring = 0;
                st->template_depth = 0;
                if (syn_push(out, i, 1, YAMD_SYNTAX_STRING) != 0) return -1;
                i++;
                {
                    size_t pos = i;
                    if (syn_scan_template_body(s, end, &pos, st, out) != 0) return -1;
                    i = pos;
                }
                continue;
            }
            if (q == '"' && (def->flags & SYN_F_HASH_INTERP)) {
                /* Ruby double-quoted string with #{...} interpolation. */
                if (st->template_depth > 0) syn_push_interp_frame(st);
                st->quote = '"';
                st->fstring = 3;
                st->template_depth = 0;
                if (syn_push(out, i, 1, YAMD_SYNTAX_STRING) != 0) return -1;
                i++;
                {
                    size_t pos = i;
                    if (syn_scan_ruby_body(s, end, &pos, st, out) != 0) return -1;
                    i = pos;
                }
                continue;
            }
            {
                int multi = (q == '`' && (def->flags & SYN_F_BACKTICK));
                size_t j = i + 1;
                int closed = 0;
                while (j < end) {
                    if (s[j] == '\\' && j + 1 < end) {
                        j += 2;
                        continue;
                    }
                    if (s[j] == q) {
                        j++;
                        closed = 1;
                        break;
                    }
                    j++;
                }
                if (!closed) j = end;
                if (syn_push(out, i, j - i, YAMD_SYNTAX_STRING) != 0) return -1;
                i = j;
                if (!closed && multi) st->quote = (unsigned char)q;
                continue;
            }
        }
        /* CSS hex colours. */
        if (def->flags & SYN_F_PROP_COLON) {
            if (s[i] == '#' && i + 1 < end) {
                size_t j = i + 1;
                while (j < end && ((s[j] >= '0' && s[j] <= '9') ||
                                   (s[j] >= 'a' && s[j] <= 'f') ||
                                   (s[j] >= 'A' && s[j] <= 'F')))
                    j++;
                if (j > i + 1) {
                    if (syn_push(out, i, j - i, YAMD_SYNTAX_NUMBER) != 0) return -1;
                    i = j;
                    continue;
                }
            }
        }
        /* Numbers. */
        if ((s[i] >= '0' && s[i] <= '9') ||
            (s[i] == '.' && i + 1 < end && s[i + 1] >= '0' && s[i + 1] <= '9')) {
            size_t n = syn_consume_number(s, end, i);
            if (n == 0) n = 1;
            if (syn_push(out, i, n, YAMD_SYNTAX_NUMBER) != 0) return -1;
            i += n;
            continue;
        }
        /* Identifiers / words. */
        if (syn_is_ident_start((unsigned char)s[i], def->flags)) {
            size_t j = i + 1;
            yamd_syntax_kind kind = YAMD_SYNTAX_TEXT;
            size_t wlen;
            const char *word;
            while (j < end && syn_is_ident_char((unsigned char)s[j])) j++;
            word = s + i;
            wlen = j - i;
            {
                int ci = (def->flags & SYN_F_CI) != 0;
                if (def->literals && syn_list_has(def->literals, strlen(def->literals), word, wlen, ci))
                    kind = YAMD_SYNTAX_LITERAL;
                else if (def->keywords &&
                         syn_list_has(def->keywords, strlen(def->keywords), word, wlen, ci))
                    kind = YAMD_SYNTAX_KEYWORD;
                else if (def->types && syn_list_has(def->types, strlen(def->types), word, wlen, ci))
                    kind = YAMD_SYNTAX_TYPE;
                else if (def->flags & SYN_F_PROP_COLON) {
                    size_t k = j;
                    while (k < end && (s[k] == ' ' || s[k] == '\t')) k++;
                    if (k < end && s[k] == ':' && !(k + 1 < end && s[k + 1] == ':'))
                        kind = YAMD_SYNTAX_TYPE;
                }
            }
            if (syn_push(out, i, wlen, kind) != 0) return -1;
            i = j;
            continue;
        }
        /* Brackets maintain the nesting depth used by incremental stopping;
         * inside a `${...}` interpolation a `{` deepens the expression and a
         * `}` that closes the interpolation returns to template text. */
        if (s[i] == '{' || s[i] == '[' || s[i] == '(') {
            st->depth++;
            if (s[i] == '{' && st->template_depth > 0) st->template_depth++;
        } else if (s[i] == '}' || s[i] == ']' || s[i] == ')') {
            if (s[i] == '}' && st->template_depth > 0) {
                st->template_depth--;
                if (st->template_depth == 0) {
                    if (syn_push(out, i, 1, YAMD_SYNTAX_TEXT) != 0) return -1;
                    i++;
                    continue;
                }
            }
            if (st->depth > 0) st->depth--;
        }
        {
            size_t j = i + 1;
            /* Merge runs of punctuation/space into one plain span. */
            while (j < end) {
                unsigned char c = (unsigned char)s[j];
                if (syn_line_comment_at(def, s, end, j) ||
                    syn_block_start_at(def, s, end, j) ||
                    syn_match_at(s, end, j, "\"\"\"") || syn_match_at(s, end, j, "'''"))
                    break;
                if (c == '"' || c == '\'' || ((def->flags & (SYN_F_BACKTICK | SYN_F_TEMPLATE)) && c == '`'))
                    break;
                if ((def->flags & SYN_F_PROP_COLON) && c == '#' && j + 1 < end &&
                    ((s[j + 1] >= '0' && s[j + 1] <= '9') ||
                     (s[j + 1] >= 'a' && s[j + 1] <= 'f') ||
                     (s[j + 1] >= 'A' && s[j + 1] <= 'F')))
                    break;
                if ((c >= '0' && c <= '9') || syn_is_ident_start(c, def->flags)) break;
                if (c == '{' || c == '[' || c == '(' || c == '}' || c == ']' || c == ')') break;
                j++;
            }
            if (syn_push(out, i, j - i, YAMD_SYNTAX_TEXT) != 0) return -1;
            i = j;
        }
    }
    return 0;
}

int yamd_syntax_scan_line(const yamd_syntax_definition *def, const char *line, size_t len,
                          yamd_syntax_state *state, yamd_syntax_tokens *out) {
    yamd_syntax_state st;

    if (!out) return -1;
    out->count = 0;
    if (!def || !state) return 0;
    if (!line) len = 0;
    st = *state;
    if (len == 0) return 0;

    if (def->flags & SYN_F_MARKUP) {
        int rc = syn_scan_markup_line(def, line, len, &st, out);
        *state = st;
        return rc;
    }
    if (def->flags & SYN_F_MARKDOWN) {
        int rc = syn_scan_markdown(line, len, &st, out, 1);
        *state = st;
        return rc;
    }
    {
        int rc = syn_scan_code(def, line, 0, len, &st, out);
        *state = st;
        return rc;
    }
}

int yamd_syntax_highlight(const yamd_syntax_definition *def, const char *text, size_t len,
                          yamd_syntax_tokens *out) {
    size_t pos = 0;
    yamd_syntax_state state;

    if (!out) return -1;
    out->count = 0;
    if (!def || !text) return 0;
    yamd_syntax_state_init(&state);
    while (pos < len) {
        size_t line_end = pos;
        yamd_syntax_tokens line_tokens;
        int k;
        while (line_end < len && text[line_end] != '\n' && text[line_end] != '\r') line_end++;
        yamd_syntax_tokens_init(&line_tokens);
        if (yamd_syntax_scan_line(def, text + pos, line_end - pos, &state, &line_tokens) != 0) {
            yamd_syntax_tokens_free(&line_tokens);
            return -1;
        }
        for (k = 0; k < line_tokens.count; k++) {
            if (syn_push(out, pos + line_tokens.items[k].start, line_tokens.items[k].len,
                         line_tokens.items[k].kind) != 0) {
                yamd_syntax_tokens_free(&line_tokens);
                return -1;
            }
        }
        yamd_syntax_tokens_free(&line_tokens);
        pos = line_end;
        if (pos < len) {
            size_t nl = pos;
            if (text[pos] == '\r') {
                pos++;
                if (pos < len && text[pos] == '\n') pos++;
            } else {
                pos++;
            }
            if (syn_push(out, nl, pos - nl, YAMD_SYNTAX_TEXT) != 0) return -1;
        }
    }
    return 0;
}

/* ---- incremental session ------------------------------------------------ */

struct yamd_syntax_session {
    const yamd_syntax_definition *def;
    char *text;
    size_t len;
    size_t cap;
    int lines;
    int cap_lines;
    int last_scanned;
    /* How many lines from the top have tokens/end states, and whether that is
     * every line. A session built by begin/scan_some is partial until the
     * worker finishes it; update treats the unscanned tail as needing work. */
    int scanned;
    int complete;
    size_t *line_start;
    size_t *line_len;
    yamd_syntax_state *start_state;
    yamd_syntax_state *end_state;
    yamd_syntax_tokens *tokens;
};

static int syn_state_equal(const yamd_syntax_state *a, const yamd_syntax_state *b) {
    int i;
    if (a->block_comment != b->block_comment || a->triple != b->triple ||
        a->quote != b->quote || a->in_tag != b->in_tag || a->tag_name != b->tag_name ||
        a->depth != b->depth || a->embed != b->embed || a->tag_embed != b->tag_embed ||
        a->tag_attr_type != b->tag_attr_type || a->tag_mime != b->tag_mime ||
        a->template_depth != b->template_depth || a->fstring != b->fstring ||
        a->template_stack_n != b->template_stack_n)
        return 0;
    for (i = 0; i < (int)a->template_stack_n; i++)
        if (a->template_stack[i] != b->template_stack[i] ||
            a->quote_stack[i] != b->quote_stack[i] ||
            a->fstring_stack[i] != b->fstring_stack[i])
            return 0;
    return 1;
}

static void syn_session_free_lines(yamd_syntax_session *s) {
    int i;
    if (s->tokens) {
        for (i = 0; i < s->cap_lines; i++) yamd_syntax_tokens_free(&s->tokens[i]);
    }
    free(s->tokens);
    free(s->line_start);
    free(s->line_len);
    free(s->start_state);
    free(s->end_state);
    s->tokens = NULL;
    s->line_start = NULL;
    s->line_len = NULL;
    s->start_state = NULL;
    s->end_state = NULL;
    s->lines = 0;
    s->cap_lines = 0;
}

static int syn_session_reserve(yamd_syntax_session *s, int need) {
    int old_cap = s->cap_lines;
    if (need <= s->cap_lines) return 0;
    {
        int nc = s->cap_lines ? s->cap_lines : 16;
        while (nc < need) nc *= 2;
        {
            size_t *ls = (size_t *)realloc(s->line_start, (size_t)nc * sizeof *ls);
            size_t *ll = (size_t *)realloc(s->line_len, (size_t)nc * sizeof *ll);
            yamd_syntax_state *ss =
                (yamd_syntax_state *)realloc(s->start_state, (size_t)nc * sizeof *ss);
            yamd_syntax_state *es =
                (yamd_syntax_state *)realloc(s->end_state, (size_t)nc * sizeof *es);
            yamd_syntax_tokens *tk =
                (yamd_syntax_tokens *)realloc(s->tokens, (size_t)nc * sizeof *tk);
            if (!ls || !ll || !ss || !es || !tk) {
                if (ls) s->line_start = ls;
                if (ll) s->line_len = ll;
                if (ss) s->start_state = ss;
                if (es) s->end_state = es;
                if (tk) s->tokens = tk;
                return -1;
            }
            s->line_start = ls;
            s->line_len = ll;
            s->start_state = ss;
            s->end_state = es;
            s->tokens = tk;
            memset(s->tokens + old_cap, 0,
                   (size_t)(nc - old_cap) * sizeof(yamd_syntax_tokens));
            s->cap_lines = nc;
        }
    }
    return 0;
}

/* Splits text into line slices: empty text has zero lines; a trailing newline
 * closes the last line rather than opening an empty one. */
static int syn_split_lines(const char *text, size_t len, size_t **starts, size_t **lens,
                           int *out_count) {
    size_t pos = 0;
    int count = 0, cap = 0;
    size_t *st = NULL, *ln = NULL;
    if (!text || len == 0) {
        *starts = NULL;
        *lens = NULL;
        *out_count = 0;
        return 0;
    }
    while (pos < len) {
        size_t ls = pos, le = pos;
        while (le < len && text[le] != '\n' && text[le] != '\r') le++;
        if (count == cap) {
            int nc = cap ? cap * 2 : 16;
            size_t *nst = (size_t *)realloc(st, (size_t)nc * sizeof *nst);
            size_t *nln = (size_t *)realloc(ln, (size_t)nc * sizeof *nln);
            if (!nst || !nln) {
                if (nst) st = nst;
                if (nln) ln = nln;
                free(st);
                free(ln);
                return -1;
            }
            st = nst;
            ln = nln;
            cap = nc;
        }
        st[count] = ls;
        ln[count] = le - ls;
        count++;
        pos = le;
        if (pos < len) {
            if (text[pos] == '\r') {
                pos++;
                if (pos < len && text[pos] == '\n') pos++;
            } else {
                pos++;
            }
        }
    }
    *starts = st;
    *lens = ln;
    *out_count = count;
    return 0;
}

static int syn_session_copy_text(yamd_syntax_session *s, const char *text, size_t len) {
    if (len + 1 > s->cap) {
        size_t nc = s->cap ? s->cap : 256;
        char *grown;
        while (nc < len + 1) nc *= 2;
        grown = (char *)realloc(s->text, nc);
        if (!grown) return -1;
        s->text = grown;
        s->cap = nc;
    }
    if (len && text) memcpy(s->text, text, len);
    s->text[len] = '\0';
    s->len = len;
    return 0;
}

yamd_syntax_session *yamd_syntax_session_new(const yamd_syntax_definition *def) {
    yamd_syntax_session *s = (yamd_syntax_session *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->def = def;
    return s;
}

void yamd_syntax_session_free(yamd_syntax_session *s) {
    if (!s) return;
    syn_session_free_lines(s);
    free(s->text);
    free(s);
}

int yamd_syntax_session_begin(yamd_syntax_session *s, const char *text, size_t len) {
    int count = 0, i;
    size_t *starts = NULL, *lens = NULL;

    if (!s) return -1;
    syn_session_free_lines(s);
    s->scanned = 0;
    s->complete = 0;
    s->last_scanned = 0;
    if (syn_session_copy_text(s, text, len) != 0) return -1;
    if (syn_split_lines(s->text, len, &starts, &lens, &count) != 0) return -1;
    if (syn_session_reserve(s, count) != 0) {
        free(starts);
        free(lens);
        return -1;
    }
    for (i = 0; i < count; i++) {
        s->line_start[i] = starts[i];
        s->line_len[i] = lens[i];
    }
    free(starts);
    free(lens);
    s->lines = count;
    s->scanned = 0;
    s->complete = count == 0;
    return 0;
}

int yamd_syntax_session_scan_some(yamd_syntax_session *s, int max_lines, int *scanned) {
    yamd_syntax_state state;
    int n = 0;

    if (scanned) *scanned = 0;
    if (!s) return -1;
    if (s->complete) return 0;
    if (max_lines < 1) max_lines = 1;
    if (s->scanned > 0) state = s->end_state[s->scanned - 1];
    else yamd_syntax_state_init(&state);
    while (s->scanned < s->lines && n < max_lines) {
        int i = s->scanned;
        s->tokens[i].count = 0;
        s->start_state[i] = state;
        if (yamd_syntax_scan_line(s->def, s->text + s->line_start[i], s->line_len[i], &state,
                                  &s->tokens[i]) != 0)
            return -1;
        s->end_state[i] = state;
        s->scanned++;
        n++;
    }
    s->last_scanned = n;
    if (s->scanned >= s->lines) s->complete = 1;
    if (scanned) *scanned = n;
    return 0;
}

int yamd_syntax_session_complete(const yamd_syntax_session *s) {
    return s && s->complete;
}

int yamd_syntax_session_set_text(yamd_syntax_session *s, const char *text, size_t len) {
    int count = 0, i;
    size_t *starts = NULL, *lens = NULL;
    yamd_syntax_state state;

    if (!s) return -1;
    syn_session_free_lines(s);
    if (syn_session_copy_text(s, text, len) != 0) return -1;
    if (syn_split_lines(s->text, len, &starts, &lens, &count) != 0) return -1;
    if (syn_session_reserve(s, count) != 0) {
        free(starts);
        free(lens);
        return -1;
    }
    for (i = 0; i < count; i++) {
        s->line_start[i] = starts[i];
        s->line_len[i] = lens[i];
    }
    free(starts);
    free(lens);
    s->lines = count;
    yamd_syntax_state_init(&state);
    for (i = 0; i < count; i++) {
        s->tokens[i].count = 0;
        s->start_state[i] = state;
        if (yamd_syntax_scan_line(s->def, s->text + s->line_start[i], s->line_len[i], &state,
                                  &s->tokens[i]) != 0)
            return -1;
        s->end_state[i] = state;
    }
    s->last_scanned = count;
    s->scanned = count;
    s->complete = 1;
    return 0;
}

int yamd_syntax_session_update(yamd_syntax_session *s, const char *text, size_t len,
                               int changed_line, int *rescanned) {
    int old_lines, old_scanned, old_complete, count = 0, i, start, cap_lines;
    size_t *starts = NULL, *lens = NULL;
    yamd_syntax_state state;
    int scanned = 0, stopped = 0;

    if (!s) return -1;
    old_lines = s->lines;
    old_scanned = s->scanned;
    old_complete = s->complete;
    if (changed_line < 0) changed_line = 0;
    if (syn_session_copy_text(s, text, len) != 0) return -1;
    if (syn_split_lines(s->text, len, &starts, &lens, &count) != 0) return -1;
    if (changed_line > count) changed_line = count;
    if (syn_session_reserve(s, count) != 0) {
        free(starts);
        free(lens);
        return -1;
    }
    for (i = 0; i < count; i++) {
        s->line_start[i] = starts[i];
        s->line_len[i] = lens[i];
    }
    free(starts);
    free(lens);
    /* A partial session scanned only the prefix; an edit below that prefix
     * still leaves the unscanned lines between it and the edit needing work,
     * so scanning starts at the earliest line that is not known to be valid. */
    cap_lines = s->cap_lines;
    if (cap_lines < 0) cap_lines = 0;
    start = changed_line;
    if (!old_complete && start > old_scanned) start = old_scanned;
    if (start < 0) start = 0;
    if (start > count) start = count;
    if (start > cap_lines) start = cap_lines;
    if (start <= 0) {
        yamd_syntax_state_init(&state);
    } else if (start - 1 < old_lines && start - 1 < cap_lines && s->end_state &&
               (old_complete || start - 1 < old_scanned)) {
        state = s->end_state[start - 1];
    } else {
        yamd_syntax_state_init(&state);
    }
    for (i = start; i < count && i < cap_lines && s->tokens && s->end_state; i++) {
        yamd_syntax_state old_end;
        int had_old;
        memset(&old_end, 0, sizeof old_end);
        had_old = i >= 0 && i < old_lines && i < cap_lines && (old_complete || i < old_scanned);
        if (had_old) old_end = s->end_state[i];
        s->tokens[i].count = 0;
        s->start_state[i] = state;
        if (yamd_syntax_scan_line(s->def, s->text + s->line_start[i], s->line_len[i], &state,
                                  &s->tokens[i]) != 0)
            return -1;
        s->end_state[i] = state;
        scanned++;
        /* Early stop is only sound when line numbers did not shift and the
         * old session was complete below the edit: an inserted or deleted line
         * shifts every cached token below it, and a partial session has no
         * valid end state to compare the remainder against. */
        if (had_old && old_complete && count == old_lines && i >= changed_line &&
            syn_state_equal(&state, &old_end)) {
            stopped = 1;
            break;
        }
    }
    s->lines = count;
    s->last_scanned = scanned;
    if (rescanned) *rescanned = scanned;
    if (stopped || i >= count) {
        s->scanned = count;
        s->complete = 1;
    }
    return 0;
}

int yamd_syntax_session_line_count(const yamd_syntax_session *s) {
    return s ? s->lines : 0;
}

int yamd_syntax_session_last_scanned(const yamd_syntax_session *s) {
    return s ? s->last_scanned : 0;
}

const yamd_syntax_span *yamd_syntax_session_spans(const yamd_syntax_session *s, int line,
                                                  int *count) {
    if (count) *count = 0;
    if (!s || line < 0 || line >= s->lines) return NULL;
    if (count) *count = s->tokens[line].count;
    return s->tokens[line].items;
}

const char *yamd_syntax_session_text(const yamd_syntax_session *s, size_t *len) {
    if (len) *len = s ? s->len : 0;
    return s ? s->text : NULL;
}

int yamd_syntax_session_matches(const yamd_syntax_session *s, const yamd_syntax_definition *def,
                                const char *text, size_t len) {
    if (!s || s->def != def || s->len != len) return 0;
    if (len == 0) return 1;
    if (!text) return 0;
    return memcmp(s->text, text, len) == 0;
}
