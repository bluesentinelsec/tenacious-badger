# Shaders

Shaders are written once, in HLSL, and run on every backend, so players can
switch backends mid-game without stranding a shader. Where a convention is
open, the engine follows Unreal's. `badger/shader.h` is the compiler.

```c
const tb_shader_loader loader = tb_shader_vfs_loader(vfs); /* Engine/ and Game/ are mounted */
const tb_shader_define defines[] = {{"NUM_LIGHTS", "4"}, {"SM6_PROFILE", NULL}};
tb_shader_preprocess_request request = {0};
request.path = "/Engine/Private/DeferredLighting.hlsl";
request.defines = defines;
request.define_count = 2;
request.loader = &loader;

tb_shader_preprocessed output = {0};
if (tb_shader_preprocess(&request, arena, &output) != TB_SHADER_OK)
{
    for (size_t index = 0; index < output.diagnostic_count; index++)
    {
        char line[512] = {0};
        (void)tb_shader_diagnostic_format(&output.diagnostics[index], line, sizeof(line));
        (void)tb_log_error(log, "%s", line);
    }
}
```

## How shaders reach the GPU

**One compiler, two times.** The engine's shader module is the compiler.
`badger-shaderc`, our counterpart of Unreal's ShaderCompileWorker, drives it
ahead of time, from CMake and when cooking. The engine calls it at run time:
for hot reload in development, for shaders a game makes while it runs, and for
whatever a game's shader libraries lack, where the game allows it. Both
produce the same bytes, and share one cache keyed on the sources, the defines,
the entry point, the target and the compiler's version (see
[The shader cache and shader libraries](shader-cache.md)).

**What each backend gets.** The compiler reads HLSL into a form of its own,
and writes each backend's input from that:

| Backend | The compiler writes | Then |
| --- | --- | --- |
| D3D12 | HLSL | DXC to DXIL: the Windows SDK's `dxc` when building, `dxcompiler.dll` at run time |
| D3D11 | HLSL, Shader Model 5, written from the compiler's own form | `D3DCompiler_47.dll`, part of Windows |
| Vulkan | SPIR-V 1.6, written from the compiler's own form | the driver |
| OpenGL | GLSL 4.10 core on Linux and macOS | the driver |
| Metal | Metal Shading Language | the OS |
| Software | C, built into the engine | the compiler the engine is built with |

DXC is the only compiler that writes DXIL, so D3D12 goes through it, and gets
each new shader model as Microsoft ships it (see
[Compiling for D3D12](#compiling-for-d3d12-dxil)). SPIR-V, GLSL and Metal are
written by our compiler, so compiling at run time works on Linux, the Steam
Deck and macOS with no SDK installed (see
[Compiling for Vulkan](#compiling-for-vulkan-spir-v)).

**`badger-shaderc`** (`tools/shaderc/`) compiles the shaders a manifest lists
into a library for each backend, in parallel, through the same shader module
and cache as the engine; the build runs it on the engine's own shaders (see
[badger-shaderc](shader-cache.md#badger-shaderc)). The engine's shaders are
the files under `shaders/` of its source tree, which the engine library
carries, so the renderer and the build compile the same text.

**Shipping.** A packaged game carries a shader library for each backend its
platform builds, as Unreal's packaged games do, so switching backends loads
shaders instead of compiling them. A library finds a shader by a key of its
sources, made without a compiler, so a shipped game needs none for the shaders
its libraries hold ([Shader libraries](shader-cache.md#shader-libraries)).

**Feature levels.** Each shader records what it needs: the portable core
(raster, compute, wave operations and bindless resources), inline ray
queries, ray-tracing pipelines, mesh shaders, or features only D3D12 has. A
backend that lacks one reports the shader unavailable, and the renderer falls
back to what it can run, saying why.

## Files and virtual paths

As in Unreal, a shader with entry points is a `.hlsl` file (Unreal's `.usf`),
and a file it includes is a `.hlsli` file (Unreal's `.ush`). Every file is
named by an absolute virtual path:

| Root | Holds |
| --- | --- |
| `/Engine/Public/` | Headers games include, such as `Common.hlsli` |
| `/Engine/Private/` | The engine's own shaders |
| `/Engine/Generated/` | Files a compile makes, such as a material's code, supplied in memory |
| `/Game/` | A game's shaders |
| `/Plugin/<name>/` | A plugin's shaders |

tb_shader_path_check() says whether a path is valid. A path starts with `/`,
has a root and at least one more component, and ends in `.hlsl` or `.hlsli`.
No component is empty, `.` or `..`, and no byte is a `\`, a `:`, a space or a
control character, so a path means the same thing on every system. The case
of a path matters, as it does in the VFS.

**Where files come from.** A compile reads files through a loader
(tb_shader_loader). tb_shader_vfs_loader() reads them from a VFS, in which
`/Engine/Public/Common.hlsli` is the name `Engine/Public/Common.hlsli`. The
engine mounts its shader directory at `Engine` and a game at `Game`, and a mod
mounted over a game overrides its shaders as it overrides its other files.

A compile can also supply files of its own in memory (`files` in the
request). They win over the loader's, and suit generated files such as
`/Engine/Generated/Material.hlsli`, and shaders a game builds at run time.

## The preprocessor

tb_shader_preprocess() reads a main file and everything it includes, and
applies the directives and macros, as DXC's preprocessor does. Its output is
the preprocessed text, every file the compile read, and its diagnostics.

**Defines** come from the request, as Unreal's compilation environment sets
them, and are defined before the main file is read: `{"NUM_LIGHTS", "4"}` is
`#define NUM_LIGHTS 4`, a value of NULL is `1`, and `""` defines the macro as
empty. A value may not hold a line break.

**Includes** name a virtual path in quotes, or a path relative to the
including file, in which `.` and `..` apply: `#include "../Public/Common.hlsli"`.
A path that climbs above its root is an error. `#include <...>` is an error
too, because a shader include always names a virtual path. An include may be
a macro that expands to a string. `#pragma once` and include guards both
keep a file from being read twice.

**Macros** are object-like and function-like, with `#` to make a string of an
argument, `##` to paste two tokens, `...` and `__VA_ARGS__`, and
`, ## __VA_ARGS__`, which drops the comma when there are no variadic
arguments. A macro never expands inside its own expansion. `__LINE__` and
`__FILE__` say where they are. Redefining a macro differently is a warning;
redefining it the same is allowed.

**Conditionals** are `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else` and `#endif`,
with `defined X` and `defined(X)`. A conditional ends in the file that opens
it. The arithmetic of `#if` is on signed 64-bit integers, in decimal, `0x`
hexadecimal, `0b` binary and `0` octal, with any suffix of `u` and `l`.
Overflow, division by zero and a shift by a negative count or more than 63 are
errors, except in operands that `&&`, `||` and `?:` do not evaluate. A name
that is not a macro is 0, and `true` is 1, as in HLSL. A floating-point number
is an error.

**Other directives.** `#line N` and `#line N "name"` say where the following
lines are reported from, as generated code needs. `#error` fails the compile
with its text and `#warning` adds a warning. Every other `#pragma`, such as
`#pragma pack_matrix(row_major)`, is passed on in the text for the compiler,
which follows `pack_matrix` (see [Reflection](#reflection)) and ignores the
rest.
An unknown directive is an error. A group that a conditional skips is not
read, so its directives and its text need not be valid.

**The text** keeps each token on the line it came from, and starts at line 1,
so a later compiler's line numbers match the source. Comments are removed and
space between tokens is one space. A jump of more than a few lines, or into
another file, is one line break, or with `TB_SHADER_LINE_MARKERS` a `#line`
that names the file and line.

**Dependencies** are the paths of every file the compile read, the main file
first, each once, in the order it was first read: what the shader cache keys
on, and what hot reload watches.

## The parser

The parser reads the preprocessed tokens into a syntax tree, which type
checking (#229) reads next. The tree records what the source says, not yet
what it means. The parser reads HLSL 2021:

- **Declarations:** structs and classes, with methods, bases and bit fields;
  interfaces; enums and `enum class`; functions, with their parameters,
  default values and semantics; variables; `cbuffer` and `tbuffer`;
  `ConstantBuffer<T>` and every resource type; `typedef`; namespaces; and
  templates of structs and functions.
- **What follows a `:`:** semantics, `register(t0, space1)`,
  `packoffset(c1.y)`, and a ray payload's `read(...)` and `write(...)`.
- **Attributes** before declarations and statements, as `[numthreads(8, 8, 1)]`,
  `[shader("closesthit")]` and `[unroll(4)]`, and as `[[vk::binding(0)]]`.
- **Modifiers**, such as `static`, `groupshared`, `row_major`, `nointerpolation`
  and `inout`. Some words are modifiers only before a declaration's type:
  geometry shaders' `triangle`, mesh shaders' `indices`, `vertices`,
  `primitives` and `payload`, and interpolation's `linear`, `centroid`,
  `noperspective` and `sample`. Elsewhere they are ordinary names, so
  `float sample = 1;` is a variable.
- **Every statement and expression**, with C's precedence; casts,
  constructors such as `float4(v, 1)`, swizzles, initializer lists, and
  template arguments on calls, as in `buffer.Load<float4>(offset)`.
- **Pragmas** the preprocessor passes on, where they are, in order.

**Types and values.** As in C, the parser tells a type from a value by what
each name was declared as, scope by scope: `(T)x` is a cast when `T` is a
type, and `T(x)` builds a `T`; when `T` is a variable, `(T)` is a value and
`T(x)` a call. A local name hides a type of the same name.

**Errors** name the file, line and column of the token at fault:
`expected ';', found 'float'`. After one, the parser skips to the end of the
statement or declaration, and reads on, so one compile reports what it can.

**Numbers.** Integers are decimal, `0x` hexadecimal, `0b` binary or `0`
octal, with a suffix of at most one `u` and two `l`s; one that does not fit
in 64 bits is an error. Floating-point numbers take a suffix of `f`, `h` or
`l`. A character constant is an error, because HLSL has none.

## Checking

Checking binds every name to what it names, decides the type of every
expression, and reports what HLSL does not allow, as DXC does. It writes
every implicit conversion into the tree, so what reads the tree next sees
each one. Types are named as HLSL writes them: `float4`, `half2x3`,
`Texture2D<float4>`, `int[3]`.

**Literals.** An integer or floating-point literal without a suffix has a
literal type, as in DXC, which takes the type its use asks for: in
`float x = 1;` the 1 is a float, and in `half h = 2 * h0;` the 2 is a half.
Integer literals have 64 bits. `u` makes a `uint`, `l` an `int64_t`, `ul` a
`uint64_t`; `f` a `float`, `h` a `half`, `l` a `double`.

**Conversions.** Numbers convert implicitly to one another, bools included.
A scalar converts to any vector or matrix, filling it. A vector converts to a
shorter one, and a matrix to a smaller one, with a warning that components
are dropped; never to a longer one. A vector and a matrix of as many
components convert to each other. A cast converts more: a struct or an array
from a scalar or from anything with as many components, component by
component. Converting a floating-point constant with a fraction to an
integer is a warning.

**Operators.** Arithmetic converts both operands to their common type:
floating point over integers, wider over narrower, unsigned over signed of
the same width. A scalar combines with a vector or a matrix; two vectors of
different lengths combine as the shorter, with a warning. Bitwise operators
take integers, and `%` takes floats too. In HLSL 2021, `&&`, `||` and `?:`
take scalar conditions; vectors use `and()`, `or()` and `select()`.
Comparisons give bools shaped as their operands.

**Overloads.** A call chooses the function whose parameters its arguments
convert to most cheaply, argument by argument: the same type, then a wider
type of the same kind, then a narrower one, then another kind; filling a
vector costs more than any of those, dropping components more, and dropping
all but one most. A call that no function is best for is ambiguous, as
`g(1)` is between `g(float)` and `g(double)`. An `out` or `inout` argument
must be assignable.

**What may be assigned.** A global that is not `static` is one of the
shader's inputs, as in DXC, and cannot be assigned; nor can a `const`, a
read-only resource's element, or a swizzle that repeats a component.

**Constants.** Array sizes, case values and template arguments must be
constant integers. Constant expressions fold as HLSL computes them: integers
wrap at their width, shift counts are masked to it, and casts truncate
toward zero.

**Statements.** Conditions are scalars. `break`, `continue`, `case` and
`default` must be where they belong, and a case value appears once in a
switch. A function that returns a value must return one on every path.

**Intrinsic functions.** HLSL's intrinsics are a table
(`src/shader/shader_intrinsics.h`): each one's name and the signatures of its
overloads, written as templates, as DXC's own table writes them. `lerp` is
`$1(float#1<a1>, $1, $1)`: three arguments of one type, any shape, of a
floating-point component. A call's arguments decide each template as DXC
decides it:

- The components of a template's arguments combine as an operator's operands
  do, so `max(int, uint)` is a `uint` and `min(half, float)` a `float`.
- A component outside the template's class becomes the class's fallback, so
  `sin(int)` is a `float` and `countbits(float)` takes a `uint`. Some classes
  take nothing else: `asfloat(uint64_t)` is an error.
- Shapes combine to the smallest vector or matrix among the arguments, and a
  scalar takes any shape: `lerp(float3, float3, float)` is a `float3`, and
  `max(float3, float4)` a `float3`, with a warning. A vector does not combine
  with a matrix. A parameter written as a scalar takes only a scalar, not
  even a `float1`: `WaveReadLaneAt(f, uint2(0, 0))` is an error.
- A literal stays literal where the class takes one: `max(1, 2)` is a
  literal int.

Then each argument converts to its parameter, and the overloads of a name are
chosen among as any call's are. `mul` has nine overloads, one for each pair of
a scalar, a vector and a matrix. The table covers arithmetic and
trigonometry, vectors and matrices, logic, bits and reinterpretation,
derivatives and pixel-shader attributes, barriers and atomics, wave and quad
operations, ray tracing, mesh shaders, `NonUniformResourceIndex` and
`printf`. A function of the shader's hides an intrinsic of its name.

**Methods of objects.** The methods of textures, buffers, streams and ray
queries are a second table (`src/shader/shader_methods.h`) in the same
language, following DXC's. A row names a method, the traits an object needs
to have it, and its overloads; an object has every row whose traits it has.
`Texture2D` and `TextureCube` share the rows of a sampled texture, `Texture2D`
adds those with offsets, and `TextureCube` those that take a clamp or a status
in an offset's place. Three things in a method's signatures come from its
object:

- `T` is the object's element, so `Texture2D<float>.Sample` returns a `float`
  and `StructuredBuffer<S>.Load` an `S`; `t` is the element's component, so
  `Texture2D<uint2>.Gather` returns a `uint4`.
- `P`, `O` and `L` are the sizes of a location to sample, of an offset or a
  gradient, and of a location to load: `Texture2DArray.Sample` takes a
  `float3` and an `int2`, and its `Load` an `int4`. An argument does not
  change them; a larger one is truncated, with a warning.
- `U` is the type a call names, `ByteAddressBuffer.Load<float4>(0)`, or else
  the type of `Store`'s value, a literal as a `uint` or a `float`, or else
  `uint`. Only `Load` and `Store` of a byte-address buffer name a type.

A texture with mip levels has a `mips` member, and a multisampled texture a
`sample` member: `t.mips[2][p]` is the texel at `p` of level 2, and
`ms.sample[3][p]` that of sample 3. The level or sample is an integer; the
location has exactly as many components as the texture's, as DXC requires,
so a `Texture2D` takes a `uint2` (or an `int2`, converted), never a `uint3`
or a `uint`. Each step has a type of its own, named as DXC names it:
`Texture2D<float>::mips_type`, then `Texture2D<float>::mips_slice_type`. A
texel read so is read-only, except a writable texture's sample.

**Descriptor heaps.** From Shader Model 6.6, the model a compile targets
(`shader_model` of the request, 6.6 by default), `ResourceDescriptorHeap`
and `SamplerDescriptorHeap` are declared, as DXC declares them, and the
RHI's bindless binding (see [Binding](rhi.md#binding-bindless-with-one-layout))
reaches every resource through them. Before 6.6 they are not declared, and
their names are free for a shader's own use; from 6.6, declaring either name
at namespace scope is a redefinition, though a local may hide it.

```hlsl
Texture2D<float4> image = ResourceDescriptorHeap[Draw.Texture];
SamplerState sampler = SamplerDescriptorHeap[Draw.Sampler];
```

- Indexing a heap gives a descriptor (`const .Resource`, `const .Sampler`,
  as DXC names them), which converts, where it initializes, is assigned, is
  passed or is cast, to what the heap holds: from the resource heap, any
  texture or buffer, writable or not, `ConstantBuffer<T>`, `TextureBuffer<T>`
  and `RaytracingAccelerationStructure`; from the sampler heap,
  `SamplerState` and `SamplerComparisonState`. Every resource converts at the
  same cost, so `f(Texture2D)` and `f(Buffer<float4>)` are ambiguous for one.
- The index is one component that converts to a `uint`, a float or a bool
  among them, with `NonUniformResourceIndex()` around it where it varies
  across a wave. A vector or a struct is an error.
- A descriptor is no value of its own: it has no members, methods, operators
  or size, converts to nothing else (`float4`, a struct, an array, a
  `RayQuery`), and neither it nor a heap can be assigned or passed `out`.
- A resource taken from the sampler heap, or a sampler from the resource
  heap, is an error that names the heap it comes from. DXC 1.8 compiles
  both, into a shader that reads the wrong kind of descriptor.

Ray tracing's constants are built in, as DXC declares them for every shader
model: `RAY_FLAG_*`, `RAYTRACING_PIPELINE_FLAG_*`, `CANDIDATE_*`,
`COMMITTED_*` and `HIT_KIND_*`, each a constant `uint`. They go wherever HLSL
asks for a constant, as `RayQuery<RAY_FLAG_CULL_NON_OPAQUE>` does. A shader
that declares one again in the outermost scope is an error.

**Not yet.** Templates come later, and so do these intrinsics: the
tessellation factor functions, the packed 8-bit types and their `pack_` and
`unpack_` functions, and the legacy `tex2D` family. The methods of
work-graph nodes and `HitObject` come with the shader models that bring them.

## The compiler's own form

A checked shader is lowered into the compiler's own form
(`src/shader/shader_form.h`), from which every backend's output is written:
HLSL for D3D12 and D3D11, SPIR-V, GLSL and Metal, and C for the software
renderer. The form follows Naga's and Tint's, which serve the
same backends:

- **Structured statements.** A function's body is a tree of blocks, `if`,
  `loop` and `switch`, never arbitrary jumps. HLSL, GLSL and Metal are written
  from it almost line for line, SPIR-V's structured control flow maps onto
  it, and it tells the CPU where lanes that diverged meet again. A `loop` has
  a continuing block, where `continue` goes and where a `do` loop tests its
  condition (`break if`); a `for` loop tests its condition at the top of its
  body. A `switch`'s cases each say whether they fall through.
- **Typed expressions, each computed once.** A function's expressions are an
  array; each has a type, and is a value or a pointer to a place (a local, a
  global, an argument passed `out`, or an element or member of one). An EMIT
  statement says where each is evaluated, and it may be used only after,
  inside the block that evaluated it.
- **Indices, not pointers.** Types, variables, functions, expressions and
  statements refer to each other by 32-bit indices, so a form is cheap to
  copy, to serialize for the shader cache, and to compare in tests.
- **HLSL's matrices.** A `float3x4` has 3 rows of 4 columns, and indexing it
  gives a row. Each backend converts to its own convention, so the HLSL that
  DXC compiles needs none.

Lowering writes out what HLSL does implicitly, so no backend handles it:

- every conversion, literals folded to their new type; a conversion that
  changes a shape (`(float2x2)v`, `S s = {1, 2, 3}`, `(S)0`) takes the value
  apart into its scalars, in HLSL's order, and builds the new one;
- `a += b`, `++` and `--` load, operate and store;
- a store through a swizzle (`v.xz = w`, `m._m01_m10 = w`) stores each
  component;
- `&&`, `||` and `?:` evaluate their second operand only when it decides,
  as HLSL 2021 does: as an operator or a select when it has no effect, by a
  branch when it calls something;
- an argument passed `out` or `inout` goes through a local, copied back after
  the call, and a default argument is passed where one was left out;
- a parameter passed by value becomes a local the function may change;
- a method becomes a function whose first parameter, `this`, points to its
  object, which it may change; a static method has none;
- a static variable, a function's included, becomes a global, and the form's
  initializer, a function each entry point calls first, stores the first
  value of each that has one, in the order of the source;
- a string literal, which only `printf` takes, is kept as written.

A shader's inputs are globals of their own spaces, each with its register
class, and the register and space `register(t3, space1)` gives it:

- a `cbuffer`, a `tbuffer` and a `ConstantBuffer<S>` are each a global in
  the uniform space, read-only, whose type is the struct of their members;
  a uniform declared alone joins `$Globals`, a constant buffer of its own, as
  in DXC;
- a texture, a buffer, a sampler or an acceleration structure, or an array of
  them, sized or not, is a global in the handle space, which a load gives
  the resource's handle from;
- `t[p]`, `b[i]` and `t.mips[m][p]` are a texel: a pointer, from a handle and
  a location (and a level or a sample), to what the resource holds there,
  which loads, stores and atomics take; a store to a resource that is not
  written is an error of the form;
- `ResourceDescriptorHeap[i]` is `i` until it converts to a resource or a
  sampler, which is a HEAP expression: the handle at that index of the
  resource heap or the sampler heap, or for a constant or texture buffer the
  struct it holds, as its global is. The heaps are globals of no space, and
  bind nothing;
- a method of a resource is an expression of the handle when it has no
  effect, and a call otherwise; a `RayQuery` is a local its methods change,
  so each of them is a call given a pointer to it.

`tb_shader_form_verify()` checks every rule of the form: indices in range,
operand types that agree, expressions evaluated before they are used,
`break` and `continue` where they belong. Every form lowering makes in the
tests is verified, and so will be every pass's output in debug builds.
`tb_shader_form_print()` writes a form as text, one statement to a line,
which the tests compare against.

Entry points are functions the form lists with their stage: each function
with `[shader("pixel")]`, and, later, the one a compile names. A function
keeps its attributes as the source writes them (`[numthreads(8, 8, 1)]`,
`[domain("tri")]`, `[patchconstantfunc("constants")]`), each argument a
literal or a name. Its parameters, its result and the members of structs keep
their semantics (`: SV_Position`, `: TEXCOORD0`) and the modifiers that say
how a value passes between stages (`nointerpolation`, `centroid`, a geometry
shader's `triangle`, a mesh shader's `vertices`). A geometry shader's stream
is a handle its methods change, given as a pointer; a tessellation shader's
patch is a handle indexed as a buffer is.

`tb_shader_form_extract()` copies the part of a form one entry point runs
into a form of its own: the functions it calls, directly or not, the globals
they use, and the initializer when it sets one of those globals. Reflection
describes that form and each backend writes it, so a resource an entry point
does not use is neither bound nor reported, as in DXC. A function that calls
itself, directly or through others, is an error, as HLSL allows no
recursion.

**Not yet.** Arrays of constant buffers, and a base struct's method called on
a derived struct, are not lowered yet. An attribute's argument must be a
literal or a name, not an expression such as `4 * 2`.

## Reflection

`tb_shader_compile()` compiles one entry point of a source for a stage, as
`dxc -E main -T ps_6_6` does, and describes what the stage takes, gives and
binds, which the RHI builds a pipeline from:

```c
tb_shader_compile_request request = {0};
request.source.path = "/Engine/Private/DeferredLighting.hlsl";
request.source.loader = &loader;
request.entry_point = "MainPS";
request.stage = TB_SHADER_STAGE_PIXEL;
tb_shader_compiled compiled = {0};
if (tb_shader_compile(&request, arena, &compiled) == TB_SHADER_OK)
{
    const tb_shader_reflection *reflection = &compiled.reflection;
    /* reflection->inputs, ->outputs, ->bindings, ->thread_group */
}
```

- **Signatures.** Each value the stage takes or gives, by its semantic's name
  and index, its component and components, and the register and first
  component it is passed in. A struct passes one element for each member, an
  array one for each element, and a matrix one for each column, or each row
  when `row_major`, the index counting up. A pixel shader's inputs say how
  they are interpolated: as their modifiers say, or a float linearly,
  `SV_Position` without perspective, and an integer or a bool not at all, as
  DXC does. A compute or ray-tracing shader has none; a geometry shader takes
  its primitive's vertex once, and gives its stream's. A hull shader's inputs
  and outputs are its control points, and its patch constants are what the
  function `[patchconstantfunc]` names gives; that function runs with it, so
  what it binds is bound. A domain shader takes its control points from its
  `OutputPatch`, and its patch constants from its other parameters. A mesh
  shader takes no signature; it gives its vertices as its outputs, and its
  primitives in the signature of patch constants, as DXC does, packed the same
  way and not interpolated (`SV_CullPrimitive` in no register).

  Registers are assigned as DXC assigns them. A vertex shader's inputs take a
  register each, in order, and a pixel shader's targets the register of their
  index. Every other signature is packed into registers of four components:
  each value, an array's or a matrix's rows together, in the first register
  and components it fits, in the order declared. A register holds values of
  one interpolation mode; clip and cull distances share registers only with
  each other; and in a register the shader's own semantics come first, then
  system values, then what the rasterizer generates (`SV_PrimitiveID`,
  `SV_IsFrontFace`). A system value passed in no register, such as
  `SV_Depth` or `SV_SampleIndex`, has none, and one that is not passed at
  all, such as `SV_Coverage` taken or `SV_GSInstanceID`, is not listed.
  Tessellation factors are where the tessellator reads them: the edges' in
  the last component of the first registers, a triangle's inside factor in
  the first component of the next, and a quad's two in the last component of
  the next two; the other patch constants pack around them, whatever their
  component, as they are not interpolated.
- **Bindings.** Each constant buffer, texture, buffer and sampler the entry
  point uses, and only those: its kind (which decides its register class),
  its shape, the element it holds, its register, space and count. One the
  source gives no register takes the lowest registers of its class free in
  space 0, in the order of the source, `$Globals` first, as DXC assigns them;
  an array of no size must be given one.
- **The thread group** of `[numthreads]`.
- **Constant buffers' layouts,** for each constant and texture buffer bound:
  its size, and each variable's offset, size, shape, and an array's elements
  and stride, a struct's members described for its first element. A bound
  `ConstantBuffer<T> draw` or `TextureBuffer<T> draw` has one top-level
  struct variable named `draw`. Its fields are members of that variable.
  A `cbuffer` or `tbuffer` block exposes its declarations as top-level
  variables. In both forms offsets are relative to the buffer's start. They are
  packed as HLSL packs a constant buffer: in registers of 16 bytes that no
  vector crosses; each array element, matrix and struct starting a register,
  the last element of an array unpadded and what follows a struct packed into
  its last register; a matrix a register for each column, or each row when
  `row_major`; a double aligned to 8; a minimum-precision value in a register
  of its own; and `packoffset(c1.y)` where it says. A matrix that says
  neither `row_major` nor `column_major` is laid out as the last `#pragma
  pack_matrix(row_major)` or `pack_matrix(column_major)` before it says,
  and by columns when none does. A parameter layout written in C is checked
  against these.

- **Features:** what the shader needs beyond the portable core of raster and
  compute shaders, among wave operations, bindless resources (an array of no
  size, or NonUniformResourceIndex()), indexing the resource descriptor heap
  and the sampler descriptor heap (each named alone, as DXC's shader flags
  name them), 64-bit floats, integers and atomics, ray queries, ray-tracing
  pipelines, mesh shaders and sampler feedback. A resource or a sampler
  taken from a heap has no binding, as in DXC. A
  backend that lacks one reports the shader unavailable, and the renderer
  falls back to what it can run, saying why. Only what the entry point
  reaches counts.

**Checked against DXC.** `tests/data/shader_reflection/` holds shaders, each
naming the arguments DXC compiles it with on its first line (`// dxc: -T
ps_6_6 -E main`), and beside each, as `NAME.dxc`, what DXC reports for it:
its bindings, signatures, buffers' layouts and the features both name, as
sorted lines. `tools/shader_reflection_goldens.py` writes them from the
Windows SDK's `dxc`; a test renders the engine's reflection as the same lines
and compares, on every platform, and a Windows job of CI runs the tool with
`--check`, so a DXC that reports otherwise fails the build. To add a case, add
a shader, run the tool, and review what it wrote.

## Compiling for D3D12: DXIL

A compile's `target` says what it writes for a GPU besides the reflection,
which every compile gives. `TB_SHADER_TARGET_DXIL` writes DXIL for D3D12
through DXC, which `tb_dxc_open()` loads (see
[DXC](platforms.md#dxc) for where it is found):

```c
tb_dxc *dxc = NULL;
tb_dxc_error error = TB_DXC_ERROR_INIT;
if (tb_dxc_open(&dxc, &error) != TB_DXC_OK)
{
    /* Unavailable: no DXC on this machine, or not Windows. error.message says why. */
}
tb_shader_compile_request request = {0};
request.source.path = "/Engine/Private/DeferredLighting.hlsl";
request.source.loader = &loader;
request.entry_point = "MainPS";
request.stage = TB_SHADER_STAGE_PIXEL;
request.target = TB_SHADER_TARGET_DXIL;
request.shader_model = TB_SHADER_MODEL(6, 6); /* 0 is the same: the default */
request.dxc = dxc;
tb_shader_compiled compiled = {0};
if (tb_shader_compile(&request, arena, &compiled) == TB_SHADER_OK)
{
    /* compiled.code, compiled.code_size: the bytecode a pipeline state takes. */
}
tb_dxc_close(dxc);
```

- **What DXC compiles.** The source as the preprocessor wrote it, once it
  has checked as the compiler checks it: defines applied and includes read,
  so DXC reads no file. DXC reads HLSL itself, every feature of every
  shader model it knows, so the text the source is written in is the most
  faithful thing to give it; HLSL is written from the compiler's own form
  only for D3DCompiler (see [Compiling for D3D11](#compiling-for-d3d11-dxbc)),
  which cannot read the source as it is written.
- **How.** As HLSL 2021 (`-HV 2021`), for the entry point (`-E`) and the
  stage's profile in the shader model (`-T ps_6_6`). A ray-tracing stage
  compiles as a library (`lib_6_6`), every entry point of the source at once.
  The shader model is `TB_SHADER_MODEL(major, minor)`, 6.6 by default, the
  D3D12 baseline; a stage needs the model that brought it (6.5 for a mesh
  shader), and DXC says so of one too old. The compiler's own checking reads
  the same model, so a shader that indexes a descriptor heap before 6.6 is
  an error before DXC is asked. A compile is optimized (`-O3`),
  or with `TB_SHADER_COMPILE_DEBUG`, unoptimized with the debug information
  PIX reads embedded (`-Od -Zi -Qembed_debug`).
- **What comes back.** A DXBC container, signed by DXC's `dxil.dll`, holding
  the program (`DXIL`), its signatures (`ISG1`, `OSG1`), its hash (`HASH`) and
  its reflection, in the caller's arena, aligned to 4 bytes.
- **DXC's errors and warnings** join the diagnostics, in the same form as
  the compiler's own. DXC reads one text, with every included file in it,
  and its validator ignores `#line`. So the text it gets has none: each
  place DXC names, a line and a column of that text, leads to the token
  there, and the diagnostic takes that token's file, line and column. An
  error in an included file is reported in that file. DXC's notes, its
  excerpts of the source and its summary of validation errors are left out;
  an error it gives no place has none.
- **The request.** A DXIL compile without DXC, an unknown target, and a
  shader model before 6 are INVALID.

The tests (`tests/shader/shader_dxil_test.c`) compile every shader of
`tests/data/shader_reflection/` into DXIL and check each container: its size,
its parts, and a hash that is not zero, which shows it is signed. They skip
where DXC is unavailable. The way DXC's messages are read back is tested on
every platform with messages written as DXC writes them
(`tests/shader/shader_dxc_test.c`).

## Compiling for D3D11: DXBC

`TB_SHADER_TARGET_DXBC` writes DXBC of Shader Model 5 for D3D11 through
D3DCompiler, which is part of Windows and which `tb_d3dcompiler_open()`
loads (see [D3DCompiler](platforms.md#d3dcompiler)):

```c
tb_d3dcompiler *compiler = NULL;
tb_d3dcompiler_error error = TB_D3DCOMPILER_ERROR_INIT;
if (tb_d3dcompiler_open(&compiler, &error) == TB_D3DCOMPILER_OK)
{
    request.target = TB_SHADER_TARGET_DXBC;
    request.d3dcompiler = compiler;
    /* request.shader_model 0 is 5.0, the only model D3D11 runs */
    tb_shader_compile(&request, arena, &compiled);
}
```

D3DCompiler reads HLSL of Shader Model 5 alone: no descriptor heaps, no
`ConstantBuffer<T>`, no templated loads, no HLSL 2021. So the compiler
writes HLSL from its own form for it (`src/shader/shader_hlsl.c`), from the
part of the form the entry point runs, as SPIR-V, GLSL and Metal will be
written:

- **What the form wrote out** (implicit conversions, compound assignments,
  short-circuit operators, `out` arguments, methods of structs, static
  variables' first values) is written as the form has it: a constant for
  each value an EMIT evaluates, in the form's order, and structured `if`,
  loops and `switch`. A loop's continuing block runs at the top of each pass
  but the first, so that `continue` runs it; a case that falls through
  repeats what the case after it does, as Shader Model 5 falls through from
  no case that does anything.
- **Constant buffers** are `cbuffer`s whose variables are named after them,
  at the registers the reflection gives them; a matrix keeps its layout. A
  struct's members are `m_` and their names, as a member may be named as
  Shader Model 5 names a type (`Buffer`). A texture written `unorm` or
  `snorm` (`RWTexture2D<unorm float4>`) keeps it: D3D11 binds a texture of
  8-bit channels for a shader to load only where the shader says so.
- **`Load<T>` and `Store<T>`** of a byte-address buffer are `Load4`,
  `Store4` and their kin, reinterpreted with `asfloat` and `asint`;
  `select`, `and` and `or` are `?:`, `&&` and `||`.
- **Descriptor heaps.** Each resource or sampler a shader takes from a heap
  gets a register of its own (`t`, `u` or `s`), after those the shader
  binds; one taken twice by the same index, as the same type, has one. The
  shader the D3D11 backend gets (`src/shader/shader_dxbc_format.h`) is the
  DXBC behind a table that says, for each such register, where its heap
  index is: a 32-bit value at an offset of `b0` (the push constants), `b1`
  or `b2`. Before each draw or dispatch, the backend reads each index from
  the constants it was given, and binds what it names: bindless resources,
  emulated for indices that are the same for the whole draw. So an index
  must be read as it is from a constant buffer (a member, an element of an
  array, a component of a vector, through `NonUniformResourceIndex()` or a
  conversion between `int` and `uint`); one the shader computes, or reads
  from a vertex, is an error where it is taken. A heap gives Shader Model 5
  only textures (2D, 2D arrays and cubes, read or written), byte-address
  buffers and samplers.
- **What Shader Model 5 lacks** is an error, said once, where it is first
  used: wave and quad operations, 16-bit and 64-bit integers, 64-bit
  floats (an option on D3D11), the intrinsics of later models, the methods
  of 64-bit and floating-point atomics and of later comparisons, register
  spaces, arrays of resources of no size, ray queries, and the stages of
  mesh shaders and ray tracing.

**How.** For the stage's profile (`vs_5_0`, `ps_5_0`, `gs_5_0`, `hs_5_0`,
`ds_5_0`, `cs_5_0`), strict, optimized (`/O3`), or with
`TB_SHADER_COMPILE_DEBUG` unoptimized with debug information (`/Od /Zi`).
The written text turns off one warning of D3DCompiler's, that a value may be
used before it is set (X4000): it is about the text, not the source, whose
every local the form sets before it is read.

**D3DCompiler's errors and warnings** join the diagnostics. Each line the
writer writes records where in the sources the statement, expression or
function it was written for is, so a message D3DCompiler places in the text,
even after the directory it ran in, is placed in the shader's own file. A
line written for no place of the source, such as a struct's member, leaves
its message with no place.

The tests (`tests/shader/shader_dxbc_test.c`) compile every shader of the
reflection corpus that Shader Model 5 can run, and check each refusal of the
others says why; they skip where D3DCompiler is unavailable. The writer, the
table and the reading of D3DCompiler's messages are tested on every platform
(`tests/shader/shader_hlsl_test.c`), with a compiler of the test's own.



## Diagnostics

Each error and warning has a virtual path, a line and a column, counted from
1, with columns in bytes. tb_shader_diagnostic_format() writes one as Visual
Studio and other editors read it:

```
/Engine/Private/Lighting.hlsl(12,5): error: macro 'SHADE' takes 2 arguments, but 1 was given
```

An error about the request itself, such as a main path that is not valid, has
no path and is written `error: ...`. After a `#line`, diagnostics report the
lines and file it gives. A compile stops after `TB_SHADER_MAX_ERRORS` errors,
with a last error that says so.

**Results.** OK means the text is complete; warnings may be among the
diagnostics. FAILED means the sources have errors, and the text is empty.
INVALID means the request is malformed: a main path that is not a valid `.hlsl`
path, a define that is not an identifier, or a file without a valid path.
NO_MEMORY means the caller's arena could not hold the output; the compile's
own work comes from an arena of its own, and running out of memory there ends
the process, as allocation does.

## Limits

Sources are untrusted: a mod or a downloaded shader is read by the same code.
Every way a source could make the compiler do unbounded work is bounded:

| Limit | Value |
| --- | --- |
| Files included inside one another, the main file counting as one | `TB_SHADER_MAX_INCLUDE_DEPTH`, 64 |
| Bytes of one file | `TB_SHADER_MAX_FILE_SIZE`, 16 MiB |
| Tokens the preprocessor makes, from files and macros alike | `TB_SHADER_MAX_TOKENS`, about a million, or the request's `max_tokens` |
| Macro invocations nested in one another's arguments, and parentheses in `#if` | 256 |
| Statements, expressions and types nested in one another | 256 |
| The height of an expression's tree, operators chained without parentheses included | 1024 |
| Errors before a compile stops, the preprocessor's and the parser's together | `TB_SHADER_MAX_ERRORS`, 64 |

A file that holds a NUL byte is refused.

## Threading

tb_shader_preprocess() and tb_shader_compile() are thread-safe when each call
has its own arena and the loader is thread-safe; compiles may share one DXC. The VFS loader is, once mounting is done, because the
VFS reads from any number of threads at once.

### Compiling for Metal

`TB_SHADER_TARGET_MSL` emits UTF-8 Metal Shading Language from a lowered
vertex, pixel or compute entry point on any desktop platform. Each payload
contains one function named `tb_main`. Pass the explicit byte length to the
Metal source compiler. Compute payloads record the HLSL thread-group dimensions
in their first line so dispatch can use the group shape declared by the shader.

The macOS build cooks the engine manifest with `badger-shaderc --backend metal`
and writes `metal.tbsl` to `Shaders/`; the macOS export carries it in
`Badger.app/Contents/Resources/Shaders`.
The build and runtime share the compiler and cache. Tests compare every
packaged payload with the runtime output.

A stage reads its constants at b0 through b2. The writer checks the native
field offsets against HLSL reflection. Indexed buffers, textures, texture
views and samplers use Metal argument buffers. Vertex input fields carry
their HLSL semantic names for pipeline reflection. Stage outputs use Metal
position, varying and color attributes.

**Rays.** A `RayQuery` is Metal's `intersection_query` over triangles and instances, and
every `RAY_FLAG` keeps its meaning. A scene is reached through an argument buffer alone,
so a shader that traces needs their second tier. The writer refuses, by name, what
Metal's query does not answer: `RayFlags()`, an instance's contribution to the hit group
index, and procedural primitives. GLSL 4.10 has no rays, and refuses them all.

### Compiling for Vulkan: SPIR-V

`TB_SHADER_TARGET_SPIRV` writes SPIR-V 1.6 for Vulkan 1.3 from the part of
the form a vertex, pixel or compute entry point runs
(`src/shader/shader_spirv.c`). The compiler writes the binary itself: no
glslang, DXC or SPIR-V Tools takes part, so a game compiles SPIR-V at run
time on any platform, and the build cooks the engine's manifest into
`vulkan.tbsl` on Windows and Linux.

- **One module, one entry point.** Each module's entry point is `main`, which
  reads the stage's inputs, calls the HLSL entry point as the form has it,
  and writes its results. The form's statements become SPIR-V's structured
  control flow one for one: an `if` is a selection with a merge block, a
  `loop` a loop header with a continue block that runs the form's continuing
  block and its `break if`, a `switch` an OpSwitch whose cases branch to the
  next case where they fall through. Statements after a `return`, `break` or
  `continue` in the same block are not written; they are never reached.
- **Matrices** are written as DXC writes them for Vulkan: a row of an HLSL
  matrix is a column of the SPIR-V matrix, so `m[i]` is the same vector in
  both, `mul(M, v)` is `OpVectorTimesMatrix(v, M)`, and a constant buffer's
  matrix, stored by HLSL's columns, is decorated `RowMajor`.
- **Constants.** `b0` is the push-constant block, at most 128 bytes; `b1` and
  `b2` are uniform buffers at bindings 0 and 1 of descriptor set 1. Each
  block's members keep the offsets the reflection gives them, as HLSL packs
  a constant buffer, which Vulkan's layout rules accept for the numbers,
  vectors, matrices and arrays of them the writer lays out.
- **Descriptor heaps.** Set 0 is the resource heap as arrays, each of
  the heap's size, indexed by the same heap index: sampled images at binding
  0 (every 2D, 2D array and cube shape aliases it), storage images at 1,
  byte-address buffers at 2, samplers at 3, and acceleration structures at 4,
  which only a device that traces rays has. A resource or sampler a
  shader holds is its heap index; each use takes the descriptor from the
  array of its shape, through `RuntimeDescriptorArray`, and an index given
  to `NonUniformResourceIndex()` is decorated `NonUniform`. A storage image of
  `unorm float4` names its format, `Rgba8`; others are formatless.
- **Ray queries** are `SPV_KHR_ray_query`'s, with every method of `RayQuery`.
  One whose template skips triangles or procedural primitives is an error, and
  those two flags are not to be given to `TraceRayInline()` either: they need a
  feature the backend does not ask for.
- **Stage variables** that are not system values are named after their
  semantic, `in.var.TEXCOORD0` and `out.var.TEXCOORD0` as DXC names them, and
  take locations in the order they are declared. The Vulkan backend links a
  pipeline's vertex attributes to a vertex shader's inputs by those names,
  and a pixel shader's inputs to its vertex shader's outputs. Integer inputs
  of a pixel shader are flat, as Vulkan requires. `SV_InstanceID` counts from
  the draw's first instance, as D3D does: `InstanceIndex - BaseInstance`.
- **`discard`** demotes the pixel to a helper invocation, so derivatives go on
  as DXIL's do. A pixel shader's origin is its top left.
- **What the writer does not write yet** is an error, said once, where the
  form first uses it: resources bound to registers rather than taken from a
  heap, structured, typed and constant buffers from a heap, 16-bit and
  64-bit types, wave operations, atomics, sampling with offsets or
  comparisons, `GetDimensions`, and the stages other than vertex, pixel and
  compute.

The tests (`tests/shader/shader_spirv_test.c`) compile the RHI's test
shaders, the engine's manifest and every shader of the reflection corpus the
writer takes, and hold each module to a structural check of its own
(`tests/support/spirv_check.c`): its header and sections, each id defined
once and before its use, blocks that end in one terminator, merges before
their branches, branches to labels of their function, every global a
function uses in the entry point's interface, and the locations, built-ins,
sets, bindings and `Block` decorations Vulkan requires.

### Compiling for OpenGL

`TB_SHADER_TARGET_GLSL` writes GLSL 4.10 core with a `main` entry point.
The macOS build cooks every raster variant in the engine manifest into
`opengl.tbsl`. A stage can reference draw-uniform buffer and texture indices
and one sampler. Indexed byte buffers use unsigned texture buffers. Stage
variables link by HLSL semantic, and pixel outputs retain their color-target
numbers. The vertex wrapper converts depth to OpenGL clip space and orients
the private targets so shader coordinates, uploads and readbacks use the
engine’s top-left origin. Presentation flips the final blit into the window.

### Compiling for the software renderer

`TB_SHADER_TARGET_C` writes a vertex or a pixel shader as C, which the engine
is built with: the software renderer has no compiler as it runs (decision
[0053](decisions/0053-a-software-renderer-in-c.md)). Its text is a function
that runs the shader for four lanes at once, a quad of pixels or four
vertices, and a table of what the shader takes, gives and reads
(`src/rhi/software/soft_shader.h`).

- **Lanes** are floats, integers or masks of 32 bits, and their operations are
  `src/rhi/software/soft_lanes.h`'s, over a kernel the build chooses: SSE2,
  NEON or portable C.
- **Branches** run for the lanes that take them. A block no lane takes is
  passed over, and a short one is run for all and chosen from.
- **What is the same for a whole draw**, such as anything made of constants
  alone, is made once, before the pixels.
- **Refused**, each with its place and a reason: a stage but these two,
  `switch`, numbers but those of 32 bits, writes to resources, a resource whose
  index is not one of the draw's constants, and the intrinsics it has no form
  of.

The C is in the source tree, in `src/rhi/software/shaders/`, so that the
engine builds where `badger-shaderc` was never built. **After a change to an
engine shader**, or to the compiler, build the target `badger_soft_shaders`,
which writes it again, and commit what changed. The test
`shaderc.the_c_in_src_rhi_software_shaders_is_up_to_date` says when it was
forgotten.
