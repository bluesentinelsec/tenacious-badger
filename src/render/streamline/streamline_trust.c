/* A file's signature, checked by Windows' own wintrust.dll and crypt32.dll,
 * which are loaded when they are asked. */
#include "streamline_trust.h"

#include "badger/library.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

/* UTF-16 units of a publisher's name, as a certificate holds it. */
#define TB_TRUST_NAME_CAPACITY 128

typedef LONG WINAPI tb_verify_trust_function(HWND window, GUID *action, void *data);
typedef CRYPT_PROVIDER_DATA *WINAPI tb_provider_data_function(HANDLE state);
typedef CRYPT_PROVIDER_SGNR *WINAPI tb_provider_signer_function(CRYPT_PROVIDER_DATA *data,
                                                                DWORD signer, BOOL counter,
                                                                DWORD counter_signer);
typedef CRYPT_PROVIDER_CERT *WINAPI tb_provider_certificate_function(CRYPT_PROVIDER_SGNR *signer,
                                                                     DWORD certificate);
typedef DWORD WINAPI tb_certificate_name_function(PCCERT_CONTEXT certificate, DWORD type,
                                                  DWORD flags, void *type_data, LPWSTR name,
                                                  DWORD capacity);

typedef struct tb_trust_functions
{
    tb_library_function verify;
    tb_library_function provider_data;
    tb_library_function provider_signer;
    tb_library_function provider_certificate;
    tb_library_function certificate_name;
} tb_trust_functions;

/* Whether the certificate that signed what was verified names a publisher. */
static bool tb_trust_names(const tb_trust_functions *functions, HANDLE verified,
                           const wchar_t *publisher)
{
    wchar_t name[TB_TRUST_NAME_CAPACITY] = {0};
    CRYPT_PROVIDER_DATA *const data =
        ((tb_provider_data_function *)functions->provider_data)(verified);

    if (data == NULL)
    {
        return false;
    }
    CRYPT_PROVIDER_SGNR *const signer =
        ((tb_provider_signer_function *)functions->provider_signer)(data, 0, FALSE, 0);
    if (signer == NULL)
    {
        return false;
    }
    /* The first of the chain is the signer's own. */
    const CRYPT_PROVIDER_CERT *const certificate =
        ((tb_provider_certificate_function *)functions->provider_certificate)(signer, 0);
    if (certificate == NULL)
    {
        return false;
    }
    (void)((tb_certificate_name_function *)functions->certificate_name)(
        certificate->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, name, TB_TRUST_NAME_CAPACITY);
    return wcscmp(name, publisher) == 0;
}

bool tb_streamline_signed_by(const wchar_t *path, const wchar_t *publisher)
{
    tb_library *trust = NULL;
    tb_library *certificates = NULL;
    tb_trust_functions functions = {0};
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    WINTRUST_FILE_INFO file = {.cbStruct = sizeof(file), .pcwszFilePath = path};
    WINTRUST_DATA data = {.cbStruct = sizeof(data),
                          .dwUIChoice = WTD_UI_NONE,
                          .fdwRevocationChecks = WTD_REVOKE_NONE,
                          .dwUnionChoice = WTD_CHOICE_FILE,
                          .pFile = &file,
                          .dwStateAction = WTD_STATEACTION_VERIFY,
                          .dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL};
    const tb_library_binding of_trust[] = {
        {"WinVerifyTrust", &functions.verify, true},
        {"WTHelperProvDataFromStateData", &functions.provider_data, true},
        {"WTHelperGetProvSignerFromChain", &functions.provider_signer, true},
        {"WTHelperGetProvCertFromChain", &functions.provider_certificate, true}};
    const tb_library_binding of_certificates[] = {
        {"CertGetNameStringW", &functions.certificate_name, true}};
    bool trusted = false;

    if (tb_library_open("wintrust.dll", TB_LIBRARY_SEARCH_SYSTEM, &trust, NULL) == TB_LIBRARY_OK &&
        tb_library_open("crypt32.dll", TB_LIBRARY_SEARCH_SYSTEM, &certificates, NULL) ==
            TB_LIBRARY_OK &&
        tb_library_bind(trust, of_trust, sizeof(of_trust) / sizeof(of_trust[0]), NULL) ==
            TB_LIBRARY_OK &&
        tb_library_bind(certificates, of_certificates, 1, NULL) == TB_LIBRARY_OK)
    {
        tb_verify_trust_function *const verify = (tb_verify_trust_function *)functions.verify;
        /* Bound above, which the analyzer cannot see. */
        if (verify != NULL)
        {
            trusted = verify(NULL, &action, &data) == ERROR_SUCCESS &&
                      tb_trust_names(&functions, data.hWVTStateData, publisher);
            data.dwStateAction = WTD_STATEACTION_CLOSE;
            (void)verify(NULL, &action, &data);
        }
    }
    tb_library_close(certificates);
    tb_library_close(trust);
    return trusted;
}
