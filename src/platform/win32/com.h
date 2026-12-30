/* What the Windows adapter and the Direct3D backends include before a header of COM: its
 * interfaces as C has them, tables of functions, called through macros such as
 * IUnknown_Release(object). A C++ compiler is given the same ones, without Direct3D's C++
 * conveniences, which want the interfaces as classes. */
#ifndef TB_WIN32_COM_H
#define TB_WIN32_COM_H

#define COBJMACROS
#if defined(__cplusplus)
#define CINTERFACE
#define D3D11_NO_HELPERS
#define D3D12_NO_HELPERS
#endif

/* An identifier, IID_IUnknown and the like, as a function of COM takes it: C passes its
 * address, and C++ a reference. */
#if defined(__cplusplus)
#define TB_COM_ID(identifier) (identifier)
#else
#define TB_COM_ID(identifier) (&(identifier))
#endif

#endif
