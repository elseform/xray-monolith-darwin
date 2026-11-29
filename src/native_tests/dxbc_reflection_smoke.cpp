#include "dxbc_reflection_dump.h"
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>

namespace
{
constexpr GUID iid{0x8d536ca1,0x0cca,0x4956,{0xa8,0x37,0x78,0x69,0x63,0x75,0x55,0x84}};
using Bytes = std::vector<unsigned char>;
void put(Bytes& b, size_t offset, uint32_t value)
{
    require(offset+4 <= b.size(), "test write outside fixture");
    for (unsigned i = 0; i < 4; ++i) b[offset+i] = unsigned(value >> (8*i));
}
uint32_t get(const Bytes& b, size_t offset)
{
    return unsigned(b.at(offset)) | (unsigned(b.at(offset+1)) << 8) |
        (unsigned(b.at(offset+2)) << 16) | (unsigned(b.at(offset+3)) << 24);
}
uint32_t fourcc(const char* p) { return unsigned(p[0]) | (unsigned(p[1])<<8) | (unsigned(p[2])<<16) | (unsigned(p[3])<<24); }
size_t text(Bytes& b, const char* s)
{
    auto offset = b.size(); b.insert(b.end(), s, s+std::strlen(s)+1); return offset;
}
void seal(Bytes& b)
{
    put(b,24, uint32_t(b.size()));
    auto sum = xray::dxbc::Checksum(b.data(), b.size());
    for (size_t i = 0; i < 4; ++i) put(b,4+i*4,sum[i]);
}
Bytes makeContainer(const std::vector<std::pair<const char*, Bytes>>& chunks)
{
    Bytes b(32+chunks.size()*4);
    put(b,0,fourcc("DXBC")); put(b,20,1); put(b,28,uint32_t(chunks.size()));
    for (size_t i = 0; i < chunks.size(); ++i)
    {
        while (b.size()%4) b.push_back(0);
        size_t offset = b.size(); put(b,32+i*4,uint32_t(offset));
        b.resize(offset+8); put(b,offset,fourcc(chunks[i].first));
        put(b,offset+4,uint32_t(chunks[i].second.size()));
        b.insert(b.end(), chunks[i].second.begin(), chunks[i].second.end());
    }
    seal(b); return b;
}
Bytes definition(bool sm5)
{
    size_t cb = sm5 ? 60 : 28, res = cb+24, var = res+32, type = var+(sm5 ? 40 : 24);
    Bytes b(type+(sm5 ? 36 : 16));
    put(b,0,1); put(b,4,uint32_t(cb)); put(b,8,1); put(b,12,uint32_t(res));
    put(b,16,sm5 ? 0xfffe0500 : 0xfffe0400); put(b,20,256);
    if (sm5)
    {
        put(b,28,fourcc("RD11"));
        const unsigned sizes[] = {60,24,32,40,36,12,0};
        for (size_t i=0;i<7;++i) put(b,32+i*4,sizes[i]);
    }
    put(b,cb+4,1); put(b,cb+8,uint32_t(var)); put(b,cb+12,32);
    put(b,var+8,32); put(b,var+12,2); put(b,var+16,uint32_t(type));
    if (sm5) { put(b,var+24,UINT(-1)); put(b,var+32,UINT(-1)); }
    // float4[2]: vector class, float type, 1 row, 4 columns, 2 elements.
    put(b,type,1u|(3u<<16)); put(b,type+4,1u|(4u<<16)); put(b,type+8,2);
    put(b,cb,uint32_t(text(b,"globals"))); put(b,res,uint32_t(text(b,"globals")));
    put(b,var,uint32_t(text(b,"colors"))); put(b,24,uint32_t(text(b,"hand-built")));
    if (sm5) put(b,type+32,uint32_t(text(b,"float4")));
    size_t defaults = b.size(); b.resize(b.size()+32,0x31); put(b,var+20,uint32_t(defaults));
    put(b,res+24,1); return b;
}
Bytes input(bool extended)
{
    Bytes b(8+(extended ? 32 : 24)); put(b,0,1); put(b,4,8);
    size_t p = extended ? 12 : 8;
    if (extended) put(b,8,2);
    put(b,p,uint32_t(text(b,"POSITION"))); put(b,p+12,3); put(b,p+16,0);
    b[p+20]=15; b[p+21]=7;
    if (extended) put(b,p+24,1); return b;
}
ID3D11ShaderReflection* reflection(const Bytes& b)
{
    ID3D11ShaderReflection* p = nullptr; require(SUCCEEDED(D3DReflect(b.data(),b.size(),IID_PPV_ARGS(&p))) && p, "fixture rejected");
    return p;
}
void reject(const Bytes& b, const char* reason)
{
    void* p = reinterpret_cast<void*>(1);
    require(FAILED(D3DReflect(b.data(),b.size(),iid,&p)) && !p, reason);
    require(*xray::dxbc::LastError(), "missing diagnostic");
}
void tests()
{
    for (bool sm5 : {false,true}) for (bool extended : {false,true})
    {
        auto b = makeContainer({{"RDEF",definition(sm5)},{extended ? "ISG1" : "ISGN",input(extended)}});
        auto* r = reflection(b);
        D3D11_SHADER_DESC sd{}; require(SUCCEEDED(r->GetDesc(&sd)), "shader descriptor");
        require(sd.ConstantBuffers==1 && sd.BoundResources==1 && sd.InputParameters==1 && sd.Version==(sm5 ? 0x10050u : 0x10040u), "shader fields");
        auto* cb = r->GetConstantBufferByIndex(0); D3D11_SHADER_BUFFER_DESC bd{};
        require(SUCCEEDED(cb->GetDesc(&bd)) && bd.Size==32 && bd.Variables==1 && !std::strcmp(bd.Name,"globals"), "buffer fields");
        auto* v = cb->GetVariableByIndex(0); D3D11_SHADER_VARIABLE_DESC vd{};
        require(SUCCEEDED(v->GetDesc(&vd)) && vd.Size==32 && vd.uFlags==2 && vd.DefaultValue && static_cast<unsigned char*>(vd.DefaultValue)[31]==0x31, "variable fields");
        D3D11_SHADER_TYPE_DESC td{}; require(SUCCEEDED(v->GetType()->GetDesc(&td)), "type descriptor");
        require(td.Class==D3D_SVC_VECTOR && td.Type==D3D_SVT_FLOAT && td.Rows==1 && td.Columns==4 && td.Elements==2, "type fields");
        auto* other = reflection(b); D3D11_SHADER_TYPE_DESC otherType{};
        other->GetConstantBufferByIndex(0)->GetVariableByIndex(0)->GetType()->GetDesc(&otherType);
        require(!std::memcmp(&td,&otherType,sizeof(td)), "type descriptor bytes differ across owners"); other->Release();
        D3D11_SHADER_INPUT_BIND_DESC rd{}; require(SUCCEEDED(r->GetResourceBindingDesc(0,&rd)) && rd.BindCount==1 && !std::strcmp(rd.Name,"globals"), "resource fields");
        require(FAILED(r->GetDesc(nullptr)) && FAILED(cb->GetDesc(nullptr)) && FAILED(v->GetDesc(nullptr)) && FAILED(v->GetType()->GetDesc(nullptr)), "null descriptors accepted");
        require(!r->GetConstantBufferByIndex(1) && !cb->GetVariableByIndex(1) && FAILED(r->GetResourceBindingDesc(1,&rd)), "bad lookup accepted");
        require(r->AddRef()==2 && r->Release()==1, "reference counting");
        void* queried = nullptr; require(SUCCEEDED(r->QueryInterface(iid,&queried)) && queried==r, "QueryInterface"); r->Release();
        GUID wrong{}; queried = reinterpret_cast<void*>(1);
        require(r->QueryInterface(wrong,&queried)==E_NOINTERFACE && !queried, "unknown IID accepted");
        std::vector<xray::dxbc::InputParameter> sig;
        require(SUCCEEDED(xray::dxbc::ReadInputSignature(b.data(),b.size(),sig)) && sig.size()==1 && sig[0].name=="POSITION" && sig[0].mask==15 && sig[0].readWriteMask==7 && sig[0].stream==(extended ? 2u : 0u) && sig[0].minPrecision==(extended ? 1u : 0u), "signature fields");
        ID3DBlob* blob=nullptr; require(SUCCEEDED(D3DGetInputSignatureBlob(b.data(),b.size(),&blob)), "signature extraction");
        require(blob->AddRef()==2 && blob->Release()==1, "blob reference counting");
        require(SUCCEEDED(xray::dxbc::ReadInputSignature(blob->GetBufferPointer(),blob->GetBufferSize(),sig)) && sig[0].name=="POSITION", "signature container"); blob->Release();
        // Objects must retain everything after the original input dies.
        std::fill(b.begin(),b.end(),0); v->GetDesc(&vd); require(!std::strcmp(vd.Name,"colors"), "borrowed variable storage"); r->Release();
    }
    auto original = makeContainer({{"RDEF",definition(true)},{"ISGN",input(false)}});
    for (size_t i = 0; i < original.size(); ++i)
        reject(Bytes(original.begin(),original.begin()+i), "truncation accepted");
    auto corrupt = [&](size_t offset, uint32_t value, bool checksum = true) {
        auto b=original; put(b,offset,value); if(checksum) seal(b); reject(b,"corrupt blob accepted");
    };
    corrupt(4,get(original,4)^1,false); corrupt(0,0); corrupt(20,2);
    corrupt(32,UINT(-1)); corrupt(32,0); corrupt(28,UINT(-1));
    size_t rd = get(original,32), sg = get(original,36), base=rd+8;
    corrupt(rd+4,UINT(-1)); corrupt(36,uint32_t(rd)); // overlap
    corrupt(base,UINT(-1)); corrupt(base+4,UINT(-1)); corrupt(base+12,UINT(-1));
    corrupt(base+24,UINT(-1)); corrupt(base+44,24); // unsupported RD11 stride
    corrupt(base+16,0xfffe0501); corrupt(base+60,UINT(-1));
    corrupt(base+60+4,UINT(-1)); corrupt(base+60+8,UINT(-1));
    corrupt(base+116+4,33); corrupt(base+116+8,33);
    corrupt(base+116+16,UINT(-1)); corrupt(base+116+20,UINT(-1));
    corrupt(sg+8,UINT(-1)); corrupt(sg+12,0); corrupt(sg+16,UINT(-1));
    corrupt(sg+16+20,0xff); // mask
    auto noNull=original; std::fill(noNull.begin()+base+get(original,base+24),noNull.begin()+rd+8+get(original,rd+4),0xff); seal(noNull); reject(noNull,"unterminated string accepted");
    auto cycle=original; put(cycle,base+156+8,1u<<16); put(cycle,base+156+12,60);
    put(cycle,base+64,156); seal(cycle); reject(cycle,"cyclic type accepted");
    auto duplicate=makeContainer({{"RDEF",definition(true)},{"RDEF",definition(true)}}); reject(duplicate,"duplicate RDEF accepted");
    duplicate=makeContainer({{"RDEF",definition(true)},{"ISGN",input(false)},{"ISG1",input(true)}}); reject(duplicate,"duplicate signature accepted");
    auto missing=makeContainer({{"ISGN",input(false)}}); reject(missing,"missing RDEF accepted");
    missing=makeContainer({{"RDEF",definition(true)}}); auto* r=reflection(missing); r->Release();
    ID3DBlob* blob=reinterpret_cast<ID3DBlob*>(1);
    require(FAILED(D3DGetInputSignatureBlob(missing.data(),missing.size(),&blob)) && !blob,"missing signature accepted");
    void* p=reinterpret_cast<void*>(1); GUID wrong{};
    require(D3DReflect(original.data(),original.size(),wrong,&p)==E_NOINTERFACE && !p,"wrong creation IID accepted");
    require(FAILED(D3DReflect(nullptr,original.size(),iid,&p)) && !p,"null data accepted");
    require(FAILED(D3DReflect(original.data(),original.size(),iid,nullptr)),"null output accepted");
    require(FAILED(D3DGetInputSignatureBlob(original.data(),original.size(),nullptr)),"null blob output accepted");
    // Deterministic mutations cover both public entry points. Re-signing gets
    // malformed references past the checksum gate; ASan/UBSan checks reads.
    uint32_t random = 0x57463566;
    for (unsigned i = 0; i < 512; ++i)
    {
        random = random*1664525u+1013904223u;
        auto b = original; size_t offset = 32+(random%(b.size()-32));
        b[offset] ^= unsigned(random>>24) | 1; seal(b);
        void* out = nullptr;
        auto hr = D3DReflect(b.data(),b.size(),iid,&out);
        if (SUCCEEDED(hr)) { require(out, "successful reflection is null"); static_cast<ID3D11ShaderReflection*>(out)->Release(); }
        else require(!out && *xray::dxbc::LastError(), "failed reflection lacks diagnostic");
        ID3DBlob* sigBlob = nullptr;
        hr = D3DGetInputSignatureBlob(b.data(),b.size(),&sigBlob);
        if (SUCCEEDED(hr)) { require(sigBlob, "successful blob is null"); sigBlob->Release(); }
        else require(!sigBlob && *xray::dxbc::LastError(), "failed signature lacks diagnostic");
    }
    // Unsupported virtual calls must fail loudly, even under NDEBUG.
    pid_t pid=fork(); require(pid>=0,"fork failed");
    if (!pid) { auto* child=reflection(original); child->GetMovInstructionCount(); _exit(99); }
    int status=0; require(waitpid(pid,&status,0)==pid && WIFSIGNALED(status) && WTERMSIG(status)==SIGABRT,"unsupported call did not abort");
    std::cout << "DXBC reflection synthetic/corruption tests passed\n";
}
}
int main(int argc, char** argv)
{
    try
    {
        if (argc==3 && std::string(argv[1])=="--dump") dumpBlob(argv[2],std::cout);
        else { require(argc==1,"usage: smoke [--dump <blob>]"); tests(); }
    }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
