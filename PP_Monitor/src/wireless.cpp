#include <windows.h>
#include <bcrypt.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

namespace wireless {
namespace {
std::mutex lock;
HINTERNET session, connection;
BCRYPT_ALG_HANDLE provider;
BCRYPT_KEY_HANDLE key;
ULONGLONG retry;
using Bytes=std::vector<UCHAR>;

struct Request {
    HINTERNET handle;
    ~Request() { if(handle) WinHttpCloseHandle(handle); }
};

bool request(Bytes &reply, Bytes *body=nullptr) {
    Request req{WinHttpOpenRequest(connection,body?L"POST":L"GET",L"/monitor",
        nullptr,WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_REFRESH)};
    auto h=req.handle;
    DWORD flags=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
    DWORD n=body?DWORD(body->size()):0;
    if (!h || !WinHttpSetOption(h,WINHTTP_OPTION_DISABLE_FEATURE,&flags,sizeof(flags)) ||
        !WinHttpSendRequest(h,WINHTTP_NO_ADDITIONAL_HEADERS,0,body?body->data():nullptr,n,n,0) ||
        !WinHttpReceiveResponse(h,nullptr)) return false;
    DWORD status=0,len=sizeof(status);
    if (!WinHttpQueryHeaders(h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
            nullptr,&status,&len,nullptr) || status!=200) return false;
    reply.clear();
    UCHAR block[1024];
    for (;;) {
        DWORD got=0;
        if (!WinHttpReadData(h,block,sizeof(block),&got) || reply.size()+got>16412) return false;
        if (!got) return true;
        reply.insert(reply.end(),block,block+got);
    }
}

bool exchange(const std::string &line,std::string &rx) {
    Bytes challenge,reply,packet(line.size()+28);
    if (!request(challenge) || challenge.size()!=16 ||
        BCryptGenRandom(nullptr,packet.data(),12,BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return false;
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce=packet.data(); info.cbNonce=12;
    info.pbAuthData=challenge.data(); info.cbAuthData=16;
    info.pbTag=packet.data()+12+line.size(); info.cbTag=16;
    ULONG n=0;
    if (BCryptEncrypt(key,(PUCHAR)line.c_str(),ULONG(line.size()),&info,nullptr,0,
            packet.data()+12,ULONG(line.size()),&n,0) || n!=line.size() ||
        !request(reply,&packet) || reply.size()<28) return false;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce=reply.data(); info.cbNonce=12;
    info.pbAuthData=packet.data(); info.cbAuthData=12;
    info.pbTag=reply.data()+reply.size()-16; info.cbTag=16;
    Bytes data(reply.size());
    if (BCryptDecrypt(key,reply.data()+12,ULONG(reply.size()-28),&info,nullptr,0,
            data.data(),ULONG(data.size()),&n,0)) return false;
    rx.append((char *)data.data(),n);
    return true;
}
}

void close() {
    std::lock_guard<std::mutex> guard(lock);
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);
    if (key) BCryptDestroyKey(key);
    if (provider) BCryptCloseAlgorithmProvider(provider,0);
    connection=session=nullptr;
    key=nullptr;
    provider=nullptr;
    retry=0;
}

// Missing settings keep USB as the default. A corrupt profile must never
// silently redirect commands to another device on a COM port.
int open() {
    wchar_t path[MAX_PATH];
    DWORD len=GetModuleFileNameW(nullptr,path,MAX_PATH);
    if (!len || len>=MAX_PATH) return -1;
    std::wstring file=std::wstring(path).substr(0,std::wstring(path).find_last_of(L'\\')+1)+L"wireless.dat";
    HANDLE h=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if (h==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND?0:-1;
    BYTE bytes[2048];
    DWORD got=0;
    BOOL ok=ReadFile(h,bytes,sizeof(bytes),&got,nullptr);
    CloseHandle(h);
    DATA_BLOB input{got,bytes},plain{};
    if (!ok || !CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&plain)) return -1;
    if (plain.cbData!=36) { LocalFree(plain.pbData); return -1; }
    auto p=plain.pbData;
    wchar_t ip[32];
    swprintf(ip,32,L"%u.%u.%u.%u",p[0],p[1],p[2],p[3]);
    bool ready=!BCryptOpenAlgorithmProvider(&provider,BCRYPT_AES_ALGORITHM,nullptr,0) &&
        !BCryptSetProperty(provider,BCRYPT_CHAINING_MODE,(PUCHAR)BCRYPT_CHAIN_MODE_GCM,sizeof(BCRYPT_CHAIN_MODE_GCM),0) &&
        !BCryptGenerateSymmetricKey(provider,&key,nullptr,0,p+4,32,0);
    SecureZeroMemory(p,36);
    LocalFree(p);
    if (ready) {
        session=WinHttpOpen(L"PlugPet Monitor",WINHTTP_ACCESS_TYPE_NO_PROXY,nullptr,nullptr,0);
        if (session && WinHttpSetTimeouts(session,1500,1500,1500,2500))
            connection=WinHttpConnect(session,ip,80,0);
    }
    if (!connection) { close(); return -1; }
    return 1;
}

bool send(const std::string &line,std::string &rx) {
    std::lock_guard<std::mutex> guard(lock);
    if (!connection || GetTickCount64()<retry) return false;
    if (exchange(line,rx)) return true;
    retry=GetTickCount64()+2500;
    return false;
}
}
