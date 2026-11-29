// Production queue policy and real DXMT draws of the production auxiliary/motion
// shaders. No game, window, profile writes, capture, or MetalFX quality claim.
#include <windows.h>
#include <d3d11.h>
#include <vkd3d_shader.h>
#include "../Layers/xrRenderPC_R4/darwin/dxmt_context_ext.h"
#include <algorithm>
#include "../Layers/xrRender/temporal_composition.h"
#include "../Layers/xrRenderPC_R4/darwin/xr_temporal_sharpness.h"
#include "../Layers/xrRenderPC_R4/darwin/xr_temporal_scale.h"
#include <thread>
#include <chrono>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

template<class T> struct Ref
{
	T* p = nullptr;
	~Ref() { if (p) p->Release(); }
	T* operator->() const { return p; }
};
static void check(bool value, const char* reason)
{
	if (!value) throw std::runtime_error(reason);
}
static void hr(HRESULT result, const char* reason) { check(SUCCEEDED(result), reason); }
static void close(float actual, float expected)
{
	if (!std::isfinite(actual) || std::abs(actual - expected) > 2e-5f)
	{
		std::fprintf(stderr, "actual %.9g expected %.9g\n", actual, expected);
		throw std::runtime_error("GPU readback mismatch");
	}
}
static std::string raw_source(const char* name)
{
	std::ifstream in(std::string(TEMPORAL_SHADER_DIR) + "/" + name);
	check(bool(in), "shader source missing");
	return std::string(std::istreambuf_iterator<char>(in), {});
}
static std::string source(const char* name)
{
	std::string text = raw_source(name);
	auto replace_all = [&](const std::string& needle, const std::string& with)
	{
		for (size_t pos = 0; (pos = text.find(needle, pos)) != std::string::npos;)
		{
			text.replace(pos, needle.size(), with);
			pos += with.size();
		}
	};
	replace_all("#include \"temporal_rcas_common.h\"", raw_source("temporal_rcas_common.h"));
	replace_all("#include \"temporal_aux_common.h\"", raw_source("temporal_aux_common.h"));
	return text;
}
static std::string world_composite_test_source()
{
	std::string text = source("temporal_world_composite.ps");
	const std::string common_stub =
		"struct p_screen { float4 hpos : SV_Position; float2 tc0 : TEXCOORD0; };\n"
		"Texture2D s_image;\n"
		"SamplerState smp_rtlinear;\n"
		"static const float4 L_sun_color = float4(1, 1, 1, 1);\n";
	for (const char* inc : {"#include \"common.h\"", "#include \"anomaly_shaders.h\""})
	{
		size_t pos = text.find(inc);
		if (pos != std::string::npos)
			text.replace(pos, std::strlen(inc), inc == std::string("#include \"common.h\"") ? common_stub : "");
	}
	return text;
}
static std::vector<unsigned char> compile(const std::string& text, const char* profile)
{
	vkd3d_shader_hlsl_source_info hlsl{};
	hlsl.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
	hlsl.entry_point = "main";
	hlsl.profile = profile;
	const vkd3d_shader_compile_option options[] = {{VKD3D_SHADER_COMPILE_OPTION_API_VERSION, VKD3D_SHADER_API_VERSION_2_1}};
	vkd3d_shader_compile_info info{};
	info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
	info.next = &hlsl;
	info.source = {text.data(), text.size()};
	info.source_type = VKD3D_SHADER_SOURCE_HLSL;
	info.target_type = VKD3D_SHADER_TARGET_DXBC_TPF;
	info.options = options;
	info.option_count = 1;
	info.log_level = VKD3D_SHADER_LOG_WARNING;
	vkd3d_shader_code code{};
	char* messages = nullptr;
	int result = vkd3d_shader_compile(&info, &code, &messages);
	if (messages) { std::fputs(messages, stderr); vkd3d_shader_free_messages(messages); }
	check(result == VKD3D_OK, "HLSL compilation failed");
	const auto* data = static_cast<const unsigned char*>(code.code);
	std::vector<unsigned char> bytes(data, data + code.size);
	vkd3d_shader_free_shader_code(&code);
	return bytes;
}

struct Gpu
{
	Ref<ID3D11Device> device;
	Ref<ID3D11DeviceContext> context;
	Ref<ID3D11VertexShader> vs;
	Ref<ID3D11RasterizerState> raster;
	Gpu()
	{
		D3D_FEATURE_LEVEL level;
		hr(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
			D3D11_SDK_VERSION, &device.p, &level, &context.p), "create DXMT device");
		auto code = compile("struct V { float4 p:SV_Position; float2 uv:TEXCOORD0; };"
			"V main(uint id:SV_VertexID) { V o; o.uv=float2((id<<1)&2,id&2);"
			"o.p=float4(o.uv.x*2-1,1-o.uv.y*2,0,1); return o; }", "vs_5_0");
		hr(device->CreateVertexShader(code.data(), code.size(), nullptr, &vs.p), "vertex shader");
		D3D11_RASTERIZER_DESC r{};
		r.FillMode = D3D11_FILL_SOLID;
		r.CullMode = D3D11_CULL_NONE;
		r.DepthClipEnable = TRUE;
		hr(device->CreateRasterizerState(&r, &raster.p), "rasterizer");
		context->RSSetState(raster.p);
		context->VSSetShader(vs.p, nullptr, 0);
		context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	}
	void texture(Ref<ID3D11Texture2D>& t, DXGI_FORMAT format, UINT w, UINT h, UINT bind,
		const void* pixels = nullptr, UINT pitch = 0)
	{
		D3D11_TEXTURE2D_DESC d{};
		d.Width=w; d.Height=h; d.MipLevels=1; d.ArraySize=1; d.Format=format;
		d.SampleDesc.Count=1; d.Usage=D3D11_USAGE_DEFAULT; d.BindFlags=bind;
		D3D11_SUBRESOURCE_DATA data{pixels,pitch,0};
		hr(device->CreateTexture2D(&d, pixels ? &data : nullptr, &t.p), "texture");
	}
	std::vector<float> read(ID3D11Texture2D* t)
	{
		D3D11_TEXTURE2D_DESC d{}; t->GetDesc(&d);
		d.Usage=D3D11_USAGE_STAGING; d.BindFlags=0; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
		Ref<ID3D11Texture2D> staging;
		hr(device->CreateTexture2D(&d, nullptr, &staging.p), "staging");
		context->CopyResource(staging.p, t);
		D3D11_MAPPED_SUBRESOURCE map{};
		hr(context->Map(staging.p, 0, D3D11_MAP_READ, 0, &map), "readback");
		std::vector<float> out(size_t(d.Width)*d.Height*4);
		for (UINT y=0; y<d.Height; ++y)
		{
			const char* row=static_cast<char*>(map.pData)+y*map.RowPitch;
			if (d.Format==DXGI_FORMAT_R16G16_FLOAT || d.Format==DXGI_FORMAT_R16G16B16A16_FLOAT)
			{
				const unsigned channels=d.Format==DXGI_FORMAT_R16G16_FLOAT ? 2 : 4;
				const auto* half=reinterpret_cast<const __fp16*>(row);
				for (UINT x=0; x<d.Width; ++x) for (unsigned c=0; c<channels; ++c)
					out[(size_t(y)*d.Width+x)*4+c]=half[x*channels+c];
			}
			else if (d.Format==DXGI_FORMAT_R8_UNORM)
            {
                const auto* bytes=reinterpret_cast<const unsigned char*>(row);
                for (UINT x=0; x<d.Width; ++x) out[(size_t(y)*d.Width+x)*4]=bytes[x]/255.f;
            }
            else if (d.Format==DXGI_FORMAT_R8G8B8A8_UNORM)
			{
				const auto* bytes=reinterpret_cast<const unsigned char*>(row);
				for (UINT x=0; x<d.Width*4; ++x) out[size_t(y)*d.Width*4+x]=bytes[x]/255.f;
			}
			else if (d.Format==DXGI_FORMAT_D32_FLOAT)
			{
				const auto* values=reinterpret_cast<const float*>(row);
				for (UINT x=0; x<d.Width; ++x) out[(size_t(y)*d.Width+x)*4]=values[x];
			}
			else std::memcpy(out.data()+size_t(y)*d.Width*4,row,d.Width*16);
		}
		context->Unmap(staging.p,0);
		return out;
	}
	void draw(ID3D11PixelShader* ps, UINT w, UINT h, ID3D11RenderTargetView* const* targets,
		UINT count, ID3D11DepthStencilView* depth, const std::vector<ID3D11ShaderResourceView*>& inputs,
		const std::vector<float>& constants, bool write_depth = true)
	{
		Ref<ID3D11Buffer> cb;
		D3D11_BUFFER_DESC b{}; b.ByteWidth=UINT(constants.size()*4); b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
		D3D11_SUBRESOURCE_DATA data{constants.data(),0,0};
		hr(device->CreateBuffer(&b,&data,&cb.p),"constants");
		Ref<ID3D11DepthStencilState> ds;
		D3D11_DEPTH_STENCIL_DESC d{};
		d.DepthEnable=depth != nullptr;
		d.DepthWriteMask=write_depth ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
		d.DepthFunc=write_depth ? D3D11_COMPARISON_ALWAYS : D3D11_COMPARISON_LESS;
		hr(device->CreateDepthStencilState(&d,&ds.p),"depth state");
		context->OMSetDepthStencilState(ds.p,0);
		D3D11_VIEWPORT v{0,0,float(w),float(h),0,1}; context->RSSetViewports(1,&v);
		context->OMSetRenderTargets(count,targets,depth);
		context->PSSetShaderResources(0,UINT(inputs.size()),inputs.data());
		context->PSSetConstantBuffers(0,1,&cb.p);
		context->PSSetShader(ps,nullptr,0);
		context->Draw(3,0);
		ID3D11ShaderResourceView* none[4]{}; context->PSSetShaderResources(0,4,none);
		context->OMSetRenderTargets(0,nullptr,nullptr);
	}
};

static void queue_tests()
{
	check(temporal_surface_compatibility("pda_overlay"), "PDA compatibility");
	check(temporal_surface_compatibility("models_scope_reticle_precise"), "precise scope");
	check(temporal_surface_compatibility("models_lfo_light_dot_weapons"), "LFO dot late");
	check(temporal_surface_compatibility("models_selflight_det_DAR"), "detector screen late");
	check(!temporal_surface_compatibility("base_lplanes"), "light planes require final material state");
	check(temporal_light_plane_compatibility("base_lplanes", true, false), "blended tritium/laser planes late");
	check(!temporal_light_plane_compatibility("base_lplanes", false, false), "opaque cigarette ember stays early");
	check(!temporal_light_plane_compatibility("base_lplanes", true, true), "depth-writing light planes stay early");
	check(!temporal_light_plane_compatibility("base_lplanes_extra", true, false), "exact light plane name");
	check(!temporal_light_plane_compatibility(nullptr, true, false), "null light plane name");
	check(temporal_surface_compatibility("model_exoscreen"), "exo arm screen late");
	check(!temporal_surface_compatibility("models_model_scope"), "weapon body stays early");
	check(!temporal_surface_compatibility("models_scope_zwrite"), "occlusion stays early");
	check(!temporal_surface_compatibility("pda_overlay_extra"), "exact compatibility name");
	check(temporal_surface_compatibility("transparent_hud"), "transparent HUD late");
	check(temporal_is_scope_stencil_writer(3, true, 255, true, 254), "3DSS reticle writes stencil 254");
	check(!temporal_is_scope_stencil_writer(3, true, 0, false, 254), "transparent_hud only tests stencil != 254");
	check(!temporal_is_scope_stencil_writer(3, false, 255, true, 254), "stencil disabled is not lens writer");
	check(!temporal_is_scope_stencil_writer(3, true, 255, false, 254), "keep op is not lens writer");
	check(!temporal_is_scope_stencil_writer(3, true, 255, true, 1), "non-254 ref is not lens writer");
	check(!temporal_is_scope_stencil_writer(0, true, 255, true, 254), "non-scope stage is not lens writer");
	check(!temporal_scope_zoom_active(0.f) && !temporal_scope_zoom_active(-0.1f), "hipfire zoom inactive");
	check(temporal_scope_zoom_active(0.05f) && temporal_scope_zoom_active(1.f), "ADS zoom active");
	for (unsigned bits=0; bits<64; ++bits)
	{
		bool ready=bits&1, svp=bits&2, hud=bits&4, cam=bits&8, marked=bits&16;
		unsigned kind=(bits&32) ? 3 : 0;
		check(temporal_defer_surface(ready,svp,hud,cam,marked,kind) ==
			(ready&&!svp&&hud&&!cam&&marked), "routing combinations");
		check(!temporal_defer_surface(ready,svp,hud,cam,marked,2), "never defer zwrite");
	}
	TemporalFrameQueue<std::shared_ptr<int>> queue;
	auto p=std::make_shared<int>(1); std::weak_ptr<int> weak=p;
	queue.push(4,std::move(p)); queue.begin(5);
	check(weak.expired() && queue.empty(5), "skipped frame drops entries");
	queue.push(5,std::make_shared<int>(2));
	auto taken=queue.take(5);
	check(taken.size()==1 && queue.take(5).empty(), "one draw even on reentry");
	auto* storage=taken.data();
	std::weak_ptr<int> drained=taken.front();
	queue.recycle(taken);
	check(taken.empty() && drained.expired(), "recycle drops drained borrows");
	queue.push(5,std::make_shared<int>(4));
	auto reused=queue.take(5);
	check(reused.data()==storage && *reused.front()==4, "next draw reuses drained storage");
	queue.push(5,std::make_shared<int>(5));
	queue.recycle(reused);
	auto reentered=queue.take(5);
	check(reentered.size()==1 && *reentered.front()==5, "recycle preserves reentrant entries");
	queue.recycle(reentered);
	queue.push(6,std::make_shared<int>(3)); queue.clear();
	check(queue.take(6).empty(), "reset cancels entries");
}

// Frozen production passes before combined preparation; independent parity oracle.
static const char* prior_motion = R"HLSL(Texture2D s_motion;
Texture2D s_depth;

uniform float4x4 m_temporal_inv_vp;
uniform float4x4 m_temporal_vp_prev;
uniform float4 temporal_jitter;

float4 main(float4 hpos : SV_Position, float2 texcoord : TEXCOORD0) : SV_Target
{
	uint mw, mh, dw, dh;
	s_motion.GetDimensions(mw, mh);
	s_depth.GetDimensions(dw, dh);
	int2 tc = int2(texcoord.x * mw, texcoord.y * mh);
	tc = clamp(tc, int2(0, 0), int2(int(mw) - 1, int(mh) - 1));
	int2 dtc = int2(texcoord.x * dw, texcoord.y * dh);
	dtc = clamp(dtc, int2(0, 0), int2(int(dw) - 1, int(dh) - 1));

	float4 stored = s_motion.Load(int3(tc, 0));
	float2 mv = stored.xy;
	const bool finite = (mv.x == mv.x) && (mv.y == mv.y) && (abs(mv.x) < 1e4) && (abs(mv.y) < 1e4);
	// Exclusion keeps stored motion; jittered HUD removes jitter without camera fill.
	if (stored.w > 0.5)
		return float4(finite ? mv : float2(0, 0), 0, 0);
	if (stored.z > 0.5)
		return float4(finite ? mv - temporal_jitter.xy : float2(0, 0), 0, 0);
	if (finite && dot(mv, mv) > 1e-12)
	{
		mv.x -= temporal_jitter.x;
		mv.y -= temporal_jitter.y;
		return float4(mv, 0, 0);
	}

	const float depth = s_depth.Load(int3(dtc, 0)).r;
	const float2 uv = (float2(dtc) + 0.5) / float2(dw, dh) - temporal_jitter.xy;
	const float4 clip = float4(uv.x * 2.0 - 1.0, -uv.y * 2.0 + 1.0, depth, 1.0);
	float4 world = mul(m_temporal_inv_vp, clip);
	if (abs(world.w) <= 1e-6) return 0;
	world.xyz /= world.w;
	const float4 prev = mul(m_temporal_vp_prev, float4(world.xyz, 1.0));
	float2 prev_uv = uv;
	if (prev.w <= 1e-6) return 0;
	prev_uv = float2(prev.x / prev.w * 0.5 + 0.5, -prev.y / prev.w * 0.5 + 0.5);
	return float4(uv - prev_uv, 0, 0);
}
)HLSL";
static const char* prior_depth = R"HLSL(struct p_screen { float4 hpos : SV_Position; float2 tc0 : TEXCOORD0; };

Texture2D s_depth;

struct temporal_depth_out
{
	float4 color : SV_Target;
	float depth : SV_Depth;
};

temporal_depth_out main(p_screen I)
{
	uint w, h;
	s_depth.GetDimensions(w, h);
	int2 tc = int2(I.tc0.x * w, I.tc0.y * h);
	tc = clamp(tc, int2(0, 0), int2(int(w) - 1, int(h) - 1));

	temporal_depth_out O;
	O.depth = s_depth.Load(int3(tc, 0)).r;
	O.color = 0;
	return O;
}
)HLSL";

static void gpu_tests()
{
	Gpu gpu;
	Ref<ID3D11PixelShader> aux, aux_depth, motion, probe, output_aux, output_depth;
	for (auto pair : {std::make_pair(&aux,"temporal_hud_aux.ps"), std::make_pair(&aux_depth,"temporal_hud_aux_depth.ps"),
		std::make_pair(&motion,"temporal_motion.ps"), std::make_pair(&output_aux,"temporal_output_aux.ps"),
		std::make_pair(&output_depth,"temporal_output_depth.ps")})
	{
		auto code=compile(source(pair.second),"ps_5_0");
		hr(gpu.device->CreatePixelShader(code.data(),code.size(),nullptr,&pair.first->p),"production pixel shader");
	}
	auto code=compile("struct O{float4 c:SV_Target;float d:SV_Depth;};"
		"O main(){O o;o.c=1;o.d=0.5;return o;}","ps_5_0");
	hr(gpu.device->CreatePixelShader(code.data(),code.size(),nullptr,&probe.p),"occlusion probe");
	constexpr UINT w=4,h=2,ow=8,oh=4;
	std::vector<float> depths(w*h), velocities(w*h*4), positions(w*h*4), heats(w*h*4);
	for (UINT i=0;i<w*h;++i)
	{
		depths[i]=(i%w<2) ? 0.2f : 0.8f;
		for (int c=0;c<4;++c) { positions[i*4+c]=float(i*10+c); heats[i*4+c]=float(100+i*10+c); }
	}
	Ref<ID3D11Texture2D> in_depth,in_motion,in_position,in_heat,out_position,out_heat,out_post,out_depth,out_probe;
	Ref<ID3D11Texture2D> in_prepared,out_odepth,out_omotion,out_oflags;
	std::vector<float> prepared(w*h*4);
	for (UINT i=0;i<w*h;++i){prepared[i*4]=0.01f*float(i+1);prepared[i*4+1]=-0.02f*float(i+1);}
	gpu.texture(in_prepared,DXGI_FORMAT_R32G32B32A32_FLOAT,w,h,D3D11_BIND_SHADER_RESOURCE,prepared.data(),w*16);
	for (auto* t : {&out_odepth,&out_omotion,&out_oflags})
		gpu.texture(*t,DXGI_FORMAT_R32G32B32A32_FLOAT,ow,oh,D3D11_BIND_RENDER_TARGET);
	Ref<ID3D11ShaderResourceView> prep;
	Ref<ID3D11RenderTargetView> rod,rom,rof;
	hr(gpu.device->CreateShaderResourceView(in_prepared.p,nullptr,&prep.p),"prepared SRV");
	hr(gpu.device->CreateRenderTargetView(out_odepth.p,nullptr,&rod.p),"output depth RTV");
	hr(gpu.device->CreateRenderTargetView(out_omotion.p,nullptr,&rom.p),"output motion RTV");
	hr(gpu.device->CreateRenderTargetView(out_oflags.p,nullptr,&rof.p),"output flags RTV");
	gpu.texture(in_depth,DXGI_FORMAT_R32_FLOAT,w,h,D3D11_BIND_SHADER_RESOURCE,depths.data(),w*4);
	gpu.texture(in_motion,DXGI_FORMAT_R32G32B32A32_FLOAT,w,h,D3D11_BIND_SHADER_RESOURCE,velocities.data(),w*16);
	gpu.texture(in_position,DXGI_FORMAT_R32G32B32A32_FLOAT,w,h,D3D11_BIND_SHADER_RESOURCE,positions.data(),w*16);
	gpu.texture(in_heat,DXGI_FORMAT_R32G32B32A32_FLOAT,w,h,D3D11_BIND_SHADER_RESOURCE,heats.data(),w*16);
	gpu.texture(out_position,DXGI_FORMAT_R32G32B32A32_FLOAT,ow,oh,D3D11_BIND_RENDER_TARGET);
	gpu.texture(out_heat,DXGI_FORMAT_R32G32B32A32_FLOAT,ow,oh,D3D11_BIND_RENDER_TARGET);
	gpu.texture(out_post,DXGI_FORMAT_R32G32B32A32_FLOAT,ow,oh,D3D11_BIND_RENDER_TARGET);
	gpu.texture(out_probe,DXGI_FORMAT_R32G32B32A32_FLOAT,ow,oh,D3D11_BIND_RENDER_TARGET);
	gpu.texture(out_depth,DXGI_FORMAT_D24_UNORM_S8_UINT,ow,oh,D3D11_BIND_DEPTH_STENCIL);
	Ref<ID3D11ShaderResourceView> ds,mv,pos,heat;
	hr(gpu.device->CreateShaderResourceView(in_depth.p,nullptr,&ds.p),"depth SRV");
	hr(gpu.device->CreateShaderResourceView(in_motion.p,nullptr,&mv.p),"motion SRV");
	hr(gpu.device->CreateShaderResourceView(in_position.p,nullptr,&pos.p),"position SRV");
	hr(gpu.device->CreateShaderResourceView(in_heat.p,nullptr,&heat.p),"heat SRV");
	Ref<ID3D11RenderTargetView> rp,rh,rpost,rt;
	hr(gpu.device->CreateRenderTargetView(out_position.p,nullptr,&rp.p),"position RTV");
	hr(gpu.device->CreateRenderTargetView(out_heat.p,nullptr,&rh.p),"heat RTV");
	hr(gpu.device->CreateRenderTargetView(out_post.p,nullptr,&rpost.p),"post position RTV");
	hr(gpu.device->CreateRenderTargetView(out_probe.p,nullptr,&rt.p),"probe RTV");
	Ref<ID3D11DepthStencilView> zd;
	hr(gpu.device->CreateDepthStencilView(out_depth.p,nullptr,&zd.p),"occlusion DSV");
	unsigned fallback_count=0, housing_rejections=0;
	// Uniform classes retain the old foreground behavior. Mixed classes exercise
	// housing/aperture edges, equal-depth boundaries, and isolated apertures.
	for (int pattern=0;pattern<6;++pattern)
	for (float j : {-0.5f,-0.125f,0.f,0.125f,0.5f})
	for (float jy : {-0.25f,0.f,0.25f})
	{
		for (UINT i=0;i<w*h;++i)
		{
			bool hud=pattern==1 || ((pattern==2 || pattern==3) && i%w<2) ||
				(pattern==4 && i!=1) || (pattern==5 && i<w);
			velocities[i*4+2]=hud ? 1.f : 0.f;
			velocities[i*4+3]=(i==1 || i==6) ? 1.f : 0.f;
			depths[i]=pattern==3 ? 1.f : ((i%w<2) ? 0.2f : 0.8f);
		}
		gpu.context->UpdateSubresource(in_depth.p,0,nullptr,depths.data(),w*4,0);
		gpu.context->UpdateSubresource(in_motion.p,0,nullptr,velocities.data(),w*16,0);
		ID3D11RenderTargetView* outputs[]={rp.p,rh.p,rpost.p};
		gpu.draw(aux.p,ow,oh,outputs,3,zd.p,{ds.p,mv.p,pos.p,heat.p},{j,jy,0,0});
		auto a=gpu.read(out_position.p),b=gpu.read(out_heat.p),post=gpu.read(out_post.p);
		ID3D11RenderTargetView* output_targets[]={rod.p,rom.p,rof.p};
		gpu.draw(output_aux.p,ow,oh,output_targets,3,nullptr,{ds.p,mv.p,prep.p},{j,jy,0,0},false);
		auto odepth=gpu.read(out_odepth.p),omotion=gpu.read(out_omotion.p),oflags=gpu.read(out_oflags.p);
		gpu.draw(output_depth.p,ow,oh,&rod.p,1,nullptr,{ds.p,mv.p},{j,jy,0,0},false);
		auto odepth_only=gpu.read(out_odepth.p);
		for (UINT i=0;i<ow*oh;++i) close(odepth_only[i*4], odepth[i*4]);
		const float zero[4]{};
		gpu.context->ClearRenderTargetView(rod.p,zero);
		ID3D11RenderTargetView* combined_outputs[]={rp.p,rh.p,rpost.p,rod.p};
		gpu.draw(aux_depth.p,ow,oh,combined_outputs,4,zd.p,{ds.p,mv.p,pos.p,heat.p},{j,jy,0,0});
		auto ca=gpu.read(out_position.p),cb=gpu.read(out_heat.p),cpost=gpu.read(out_post.p),cdepth=gpu.read(out_odepth.p);
		check(ca==a && cb==b && cpost==post, "temporal_hud_aux_depth matches temporal_hud_aux");
		for (UINT i=0;i<ow*oh;++i) close(cdepth[i*4], odepth_only[i*4]);
		gpu.context->ClearRenderTargetView(rt.p,zero);
		gpu.draw(probe.p,ow,oh,&rt.p,1,zd.p,{},std::vector<float>(4),false);
		auto occlusion=gpu.read(out_probe.p);
		for (UINT y=0;y<oh;++y) for (UINT x=0;x<ow;++x)
		{
			UINT center=UINT((y+.5f)/oh*h)*w+UINT((x+.5f)/ow*w);
			bool hud=velocities[center*4+2]>.5f;
			int bx=int(std::floor(((x+0.5f)/ow+j)*w-0.5f));
			int by=int(std::floor(((y+0.5f)/oh+jy)*h-0.5f));
			float near=2,far=-1,near_distance=1e10f;
			UINT index=center;
			for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx)
			{
				int sx=std::max(0,std::min(int(w)-1,bx+dx)),sy=std::max(0,std::min(int(h)-1,by+dy));
				UINT i=sy*w+sx;
				float px=sx+.5f-((x+.5f)/ow+j)*w,py=sy+.5f-((y+.5f)/oh+jy)*h;
				float distance=px*px+py*py;
				bool sample_hud=velocities[i*4+2]>.5f;
				if (sample_hud!=hud)
				{
					if(!hud)++housing_rejections;
					continue;
				}
				far=std::max(far,depths[i]);
				if(depths[i]<near||(depths[i]==near&&distance<near_distance)){near=depths[i];index=i;near_distance=distance;}
			}
			if(near==2){near=far=depths[center];++fallback_count;}
			int post_sx=std::max(0,std::min(int(w)-1,int(std::floor(((x+.5f)/ow+j)*w))));
			int post_sy=std::max(0,std::min(int(h)-1,int(std::floor(((y+.5f)/oh+jy)*h))));
			const UINT expected_post_index=UINT(post_sy)*w+UINT(post_sx);
			for(int c=0;c<4;++c)
			{
				close(a[(y*ow+x)*4+c],positions[index*4+c]);
				close(b[(y*ow+x)*4+c],heats[index*4+c]);
				close(post[(y*ow+x)*4+c],positions[expected_post_index*4+c]);
			}
			// Nearest-depth depth, canonical motion and flags share the position/heat
			// sample; motion is the prepared UV displacement, unscaled.
			close(odepth[(y*ow+x)*4],depths[index]);
			close(omotion[(y*ow+x)*4],prepared[index*4]);
			close(omotion[(y*ow+x)*4+1],prepared[index*4+1]);
			close(oflags[(y*ow+x)*4],velocities[index*4+2]>.5f?1.f:0.f);
			close(oflags[(y*ow+x)*4+1],velocities[index*4+3]>.5f?1.f:0.f);
			// The aux depth is the farthest same-class depth, so late screens on a
			// sloped surface are not cut (temporal_hud_aux.ps).
			close(occlusion[(y*ow+x)*4],far>0.5f?1.f:0.f);
		}
		// Known boundary pixel: old nearest-depth dilation chose housing texel 1
		// (position 10, depth .2). It must retain world texel 2 (20, depth .8).
		if((pattern==2 || pattern==3) && j==-.125f && jy==0)
		{
			close(a[4*4],20.f);close(b[4*4],120.f);close(occlusion[4*4],1.f);
		}
		// Sky next to a near surface: nearest depth grows the surface (texel 1,
		// position 10). The post image keeps the closer centre (texel 2, position 20).
		if(pattern==0 && j==0.f && jy==0.f)
		{
			close(a[4*4],10.f);close(post[4*4],20.f);
		}
	}
	check(fallback_count>0 && housing_rejections>0,"boundary and empty-footprint coverage");
	std::printf("auxiliary: 90 boundary/jitter cases, %u center fallbacks, %u housing rejections passed\n",
		fallback_count,housing_rejections);
	Ref<ID3D11PixelShader> distort;
	{
		auto code=compile(source("temporal_distort.ps"),"ps_5_0");
		hr(gpu.device->CreatePixelShader(code.data(),code.size(),nullptr,&distort.p),"distort resample");
	}
	Ref<ID3D11SamplerState> linear;
	D3D11_SAMPLER_DESC sampler{};
	sampler.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
	hr(gpu.device->CreateSamplerState(&sampler,&linear.p),"linear clamp");
	constexpr UINT sw=4,sh=2,dw=8,dh=4;
	std::vector<float> mask(sw*sh*4);
	for(UINT y=0;y<sh;++y) for(UINT x=0;x<sw;++x)
	{
		float* p=&mask[(y*sw+x)*4];
		p[0]=float(x*10+y); p[1]=100.f+x; p[2]=200.f+y; p[3]=1.f;
	}
	Ref<ID3D11Texture2D> in_mask,out_mask;
	gpu.texture(in_mask,DXGI_FORMAT_R32G32B32A32_FLOAT,sw,sh,D3D11_BIND_SHADER_RESOURCE,mask.data(),sw*16);
	gpu.texture(out_mask,DXGI_FORMAT_R32G32B32A32_FLOAT,dw,dh,D3D11_BIND_RENDER_TARGET);
	Ref<ID3D11ShaderResourceView> mask_srv;
	Ref<ID3D11RenderTargetView> mask_rtv;
	hr(gpu.device->CreateShaderResourceView(in_mask.p,nullptr,&mask_srv.p),"distort SRV");
	hr(gpu.device->CreateRenderTargetView(out_mask.p,nullptr,&mask_rtv.p),"distort RTV");
	auto bilinear=[&](float u, float v, int c)
	{
		u=std::max(0.f,std::min(1.f,u)); v=std::max(0.f,std::min(1.f,v));
		const float fx=u*sw-0.5f, fy=v*sh-0.5f;
		const int x0=int(std::floor(fx)), y0=int(std::floor(fy));
		const float tx=fx-x0, ty=fy-y0;
		auto at=[&](int x, int y)
		{
			x=std::max(0,std::min(int(sw)-1,x)); y=std::max(0,std::min(int(sh)-1,y));
			return mask[(y*sw+x)*4+c];
		};
		const float a=at(x0,y0), b=at(x0+1,y0), d=at(x0,y0+1), e=at(x0+1,y0+1);
		return a*(1-tx)*(1-ty)+b*tx*(1-ty)+d*(1-tx)*ty+e*tx*ty;
	};
	for (float jx : {-0.5f/sw, 0.f, 0.5f/sw}) for (float jy : {-0.5f/sh, 0.f, 0.25f/sh})
	{
		gpu.context->PSSetSamplers(0,1,&linear.p);
		gpu.draw(distort.p,dw,dh,&mask_rtv.p,1,nullptr,{mask_srv.p},{jx,jy,0,0});
		ID3D11SamplerState* none=nullptr; gpu.context->PSSetSamplers(0,1,&none);
		auto pixels=gpu.read(out_mask.p);
		for(UINT y=0;y<dh;++y) for(UINT x=0;x<dw;++x)
		{
			const float u=(x+.5f)/dw+jx, v=(y+.5f)/dh+jy;
			// Border taps depend on clamp-address rounding. Interior taps are the contract.
			if (u < 0.5f/sw || v < 0.5f/sh || u > 1.f - 0.5f/sw || v > 1.f - 0.5f/sh) continue;
			for(int c=0;c<4;++c) close(pixels[(y*dw+x)*4+c], bilinear(u,v,c));
		}
	}
	std::puts("distort resample: bilinear jitter removal passed");
	// Camera reprojection under X magnification distinguishes jittered and
	// unjittered coordinates; HUD/excluded vectors must bypass camera fill and HUD
	// vectors lose jitter like world vectors.
	for (UINT i=0;i<w*h;++i)depths[i]=(i%w<2) ? 0.2f : 0.8f;
	gpu.context->UpdateSubresource(in_depth.p,0,nullptr,depths.data(),w*4,0);
	velocities={0,0,0,0, .25f,.125f,0,0, .25f,.125f,1,0, 0,0,1,1,
		0,0,0,0, .25f,.125f,0,0, .25f,.125f,1,0, 0,0,1,1};
	gpu.context->UpdateSubresource(in_motion.p,0,nullptr,velocities.data(),w*16,0);
	std::vector<float> constants(36);for(int i=0;i<4;++i){constants[i*5]=1;constants[16+i*5]=1;}
	constants[16]=2;constants[32]=.125f;constants[33]=-.25f;
	gpu.draw(motion.p,ow,oh,&rp.p,1,nullptr,{mv.p,ds.p},constants);
	auto result=gpu.read(out_position.p);
	for(UINT y=0;y<oh;++y)for(UINT x=0;x<ow;++x)
	{
		UINT sx=UINT((x+.5f)/ow*w);float ex=0,ey=0;
		if(sx==0)ex=.5f-((sx+.5f)/w-.125f);
		if(sx==1){ex=.125f;ey=.375f;}
		if(sx==2){ex=.125f;ey=.375f;} // HUD: jitter removed, no camera fill
		close(result[(y*ow+x)*4],-ex);close(result[(y*ow+x)*4+1],-ey);
		close(result[(y*ow+x)*4+2],0);close(result[(y*ow+x)*4+3],0);
	}
	// Compare the previous prepared format with RG16F using identical production
	// shader inputs. Zero jitter represents fixed mode; both signs cover temporal.
	for (float jitter : {-1.f,0.f,1.f}) for (unsigned invalid=0; invalid<3; ++invalid)
	{
		constants[32]=jitter*.125f; constants[33]=-jitter*.25f;
		constants[31]=invalid==2 ? -1.f : 1.f; // invalid previous clip W
		auto input=velocities;
		if (invalid==1) for (UINT i=0;i<w*h;++i) input[i*4]=NAN;
		gpu.context->UpdateSubresource(in_motion.p,0,nullptr,input.data(),w*16,0);
		std::vector<float> baseline;
		for (auto format : {DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R16G16_FLOAT})
		{
			Ref<ID3D11Texture2D> prepared;
			Ref<ID3D11RenderTargetView> target;
			gpu.texture(prepared,format,ow,oh,D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE);
			hr(gpu.device->CreateRenderTargetView(prepared.p,nullptr,&target.p),"prepared motion RTV");
			gpu.draw(motion.p,ow,oh,&target.p,1,nullptr,{mv.p,ds.p},constants);
			auto pixels=gpu.read(prepared.p);
			if (baseline.empty()) baseline=std::move(pixels);
			else for (UINT i=0;i<ow*oh;++i) for (unsigned c=0;c<2;++c)
				check(pixels[i*4+c]==baseline[i*4+c],"RG16F prepared XY parity");
		}
	}
	std::puts("prepared motion: RGBA16F/RG16F exact XY parity, fixed/temporal jitter, HUD/exclusion and invalid inputs passed");
	Ref<ID3D11PixelShader> old_motion, old_depth;
	for (auto pair : {std::make_pair(&old_motion,prior_motion),std::make_pair(&old_depth,prior_depth)})
	{
		auto bytes=compile(pair.second,"ps_5_0");
		hr(gpu.device->CreatePixelShader(bytes.data(),bytes.size(),nullptr,&pair.first->p),"baseline shader");
	}
	unsigned cases=0;
	// Same-size production layout and mismatched input/output dimensions exercise
	// clamped texel coordinates. Both clip-W rejection branches must retain depth.
	for (UINT width : {w,ow}) for (float jitter : {-1.f,0.f,1.f})
	for (unsigned invalid=0; invalid<5; ++invalid)
	{
		constants.assign(36,0.f);
		for(int i=0;i<4;++i){constants[i*5]=1;constants[16+i*5]=1;}
		constants[16]=2; constants[32]=jitter*.125f; constants[33]=-jitter*.25f;
		if(invalid==2) constants[31]=-1; // previous W
		if(invalid==3) constants[15]=0; // world W
		auto input=velocities;
		if(invalid==1) for(UINT i=0;i<w*h;++i) input[i*4]=NAN;
		if(invalid==4) for(UINT i=0;i<w*h;++i) input[i*4]=1e4f;
		gpu.context->UpdateSubresource(in_motion.p,0,nullptr,input.data(),w*16,0);
		std::vector<float> baseline_xy,baseline_z;
		for (bool combined : {false,true})
		{
			Ref<ID3D11Texture2D> xy,z;
			Ref<ID3D11RenderTargetView> target;
			Ref<ID3D11DepthStencilView> depth_target;
			gpu.texture(xy,DXGI_FORMAT_R16G16_FLOAT,width,h,D3D11_BIND_RENDER_TARGET);
			gpu.texture(z,DXGI_FORMAT_D32_FLOAT,width,h,D3D11_BIND_DEPTH_STENCIL);
			hr(gpu.device->CreateRenderTargetView(xy.p,nullptr,&target.p),"combined RTV");
			hr(gpu.device->CreateDepthStencilView(z.p,nullptr,&depth_target.p),"combined DSV");
			gpu.context->ClearDepthStencilView(depth_target.p,D3D11_CLEAR_DEPTH,0.37f,0);
			if(combined) gpu.draw(motion.p,width,h,&target.p,1,depth_target.p,{mv.p,ds.p},constants);
			else
			{
				gpu.draw(old_depth.p,width,h,&target.p,1,depth_target.p,{ds.p},constants);
				gpu.draw(old_motion.p,width,h,&target.p,1,nullptr,{mv.p,ds.p},constants);
			}
			auto pixels=gpu.read(xy.p), depth_pixels=gpu.read(z.p);
			if(!combined){baseline_xy=pixels;baseline_z=depth_pixels;}
			else for(UINT y=0;y<h;++y) for(UINT x=0;x<width;++x)
			{
				const UINT i=y*width+x, sx=UINT((x+.5f)/width*w);
				check(depth_pixels[i*4]==baseline_z[i*4],"combined exact native test depth parity");
				check(depth_pixels[i*4]==depths[y*w+sx],"every motion branch preserves scene depth");
				for(unsigned c=0;c<2;++c) check(pixels[i*4+c]==-baseline_xy[i*4+c],"canonical motion negates legacy XY exactly once");
			}
		}
		++cases;
	}
	std::printf("combined preparation: %u exact depth / canonical sign conversion cases passed\n",cases);

    // Production conversion: zero static motion through changing jitter,
    // camera reprojection and object vectors in right/down normalized UV units.
    for (unsigned mode = 0; mode < 4; ++mode) for (float sign : {-1.f, 0.f, 1.f})
    {
        constants.assign(36, 0.f);
        for (unsigned i=0;i<4;++i) { constants[i*5]=1; constants[16+i*5]=1; }
        constants[32]=sign*.125f; constants[33]=sign*.25f;
        if (mode==1) // 90-degree camera roll: previous clip XY = (-currentY, currentX)
        { constants[16]=0; constants[17]=1; constants[20]=-1; constants[21]=0; }
        if (mode==2) constants[24]=.5f; // X displacement depends on depth
        std::vector<float> input(w*h*4, 0.f);
        if (mode==0 || mode==3) for (unsigned i=0;i<w*h;++i)
        {
            input[4*i]=constants[32]+(mode==3 ? .25f : 0.f);
            input[4*i+1]=constants[33]+(mode==3 ? -.125f : 0.f);
        }
        gpu.context->UpdateSubresource(in_motion.p,0,nullptr,input.data(),w*16,0);
        gpu.draw(motion.p,w,h,&rp.p,1,nullptr,{mv.p,ds.p},constants);
        const auto pixels=gpu.read(out_position.p);
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x)
        {
            const float uv=(x+.5f)/w-constants[32];
            float ex=0,ey=0;
            if(mode==1)
            { const float vy=(y+.5f)/h-constants[33]; ex=vy-uv; ey=1.f-uv-vy; }
            if(mode==2) ex=.25f*depths[y*w+x];
            if(mode==3) { ex=-.25f; ey=.125f; }
            // The readback allocation is output-sized; the draw uses scene extent.
            close(pixels[(y*ow+x)*4],ex);
            close(pixels[(y*ow+x)*4+1],ey);
            close(pixels[(y*ow+x)*4]*float(w),ex*float(w));
            close(pixels[(y*ow+x)*4+1]*float(h),ey*float(h));
        }
    }
    std::puts("canonical motion: static jitter, camera rotation/translation parallax, moving object and positive pixel scale passed");

}


// Compare physical routing against the former copy-back route. The filter is
// production HLSL; small deterministic consumers isolate late snapshot/HUD,
// HDR target alternation and final source selection from effect quality.
static void sharpen_routing_tests()
{
    Gpu gpu;
    Ref<ID3D11PixelShader> sharpen, consumer;
    auto code=compile(source("temporal_sharpen.ps"),"ps_5_0");
    hr(gpu.device->CreatePixelShader(code.data(),code.size(),nullptr,&sharpen.p),"routing sharpen");
    code=compile("Texture2D<float4> image:register(t0);"
        "cbuffer C:register(b0){float4 params;}"
        "float4 main(float4 p:SV_Position):SV_Target{"
        "float4 c=image.Load(int3(p.xy,0));"
        "if(params.x==1 && uint(p.x)%3==0) return float4(c.rgb*.5+.125,c.a);"
        "if(params.x==2) return float4(c.rgb*.75+.0625,1);"
        "if(params.x==3) return float4(c.rgb+.03125,1);"
        "return c;}","ps_5_0");
    hr(gpu.device->CreatePixelShader(code.data(),code.size(),nullptr,&consumer.p),"routing consumer");
    unsigned cases=0;
    constexpr UINT w=17,h=9;
    for(auto format : {DXGI_FORMAT_R8G8B8A8_UNORM,DXGI_FORMAT_R16G16B16A16_FLOAT})
    for(float strength : {0.f,.9f,2.f})
    for(bool hud : {false,true})
    for(unsigned effects=0;effects<4;++effects)
    {
        std::vector<float> results[2];
        for(unsigned direct=0;direct<2;++direct)
        {
            // Slot 0 retains the reconstruction UAV; slot 1 is RT-only scratch.
            Ref<ID3D11Texture2D> tex[4];
            Ref<ID3D11RenderTargetView> rtv[4];
            Ref<ID3D11ShaderResourceView> srv[4];
            for(unsigned i=0;i<4;++i)
            {
                gpu.texture(tex[i],format,w,h,D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET|
                    (i==0 ? D3D11_BIND_UNORDERED_ACCESS : 0));
                hr(gpu.device->CreateRenderTargetView(tex[i].p,nullptr,&rtv[i].p),"routing RTV");
                hr(gpu.device->CreateShaderResourceView(tex[i].p,nullptr,&srv[i].p),"routing SRV");
            }
            // Seed nonuniform detail/alpha in the actual storage format.
            std::vector<unsigned char> rgba(w*h*4);
            std::vector<__fp16> half(w*h*4);
            for(UINT i=0;i<w*h*4;++i)
            {
                rgba[i]=(i*37+i/7)%256;
                half[i]=float(rgba[i])/128.f-.25f;
            }
            gpu.context->UpdateSubresource(tex[0].p,0,nullptr,
                format==DXGI_FORMAT_R8G8B8A8_UNORM ? static_cast<void*>(rgba.data()) : half.data(),
                w*(format==DXGI_FORMAT_R8G8B8A8_UNORM ? 4 : 8),0);
            unsigned image=0;
            if(strength>0)
            {
                gpu.draw(sharpen.p,w,h,&rtv[1].p,1,nullptr,{srv[0].p},{strength,0,0,0});
                if(direct) image=1;
                else gpu.context->CopyResource(tex[0].p,tex[1].p);
            }
            if(hud)
            {
                gpu.context->CopyResource(tex[2].p,tex[image].p);
                // Late HUD samples the snapshot and writes the current image.
                gpu.draw(consumer.p,w,h,&rtv[image].p,1,nullptr,{srv[2].p},{1,0,0,0});
            }
            for(unsigned effect=0;effect<2;++effect) if(effects&(1u<<effect))
            {
                const unsigned dst=1-image;
                check(dst!=image,"HDR source/destination separation");
                gpu.draw(consumer.p,w,h,&rtv[dst].p,1,nullptr,{srv[image].p},{float(effect+2),0,0,0});
                image=dst;
            }
            gpu.draw(consumer.p,w,h,&rtv[3].p,1,nullptr,{srv[image].p},{0,0,0,0});
            results[direct]=gpu.read(tex[3].p);
            D3D11_TEXTURE2D_DESC desc{};tex[0]->GetDesc(&desc);
            check(desc.BindFlags&D3D11_BIND_UNORDERED_ACCESS,"reconstruction remains UAV-writable");
            Ref<ID3D11UnorderedAccessView> uav;
            hr(gpu.device->CreateUnorderedAccessView(tex[0].p,nullptr,&uav.p),"next reconstruction UAV");
        }
        check(results[0]==results[1],"exact copy-back/direct composition pixel parity");
        ++cases;
    }
    std::printf("sharpen routing: %u exact SDR/FP16 zero/nonzero, late HUD and HDR alternation pairs passed\n",cases);
}

static void sharpness_tests()
{
    float parsed = -1.f;
    for (const char* text : {"nan", "inf", "-0.1", "2.1", "1x", "", "1 2"})
        check(!xr_temporal_parse_sharpness(text, parsed) && parsed == -1.f, "reject invalid sharpness");
    check(xr_temporal_parse_sharpness("0", parsed) && parsed == 0.f, "zero strength");
    check(xr_temporal_parse_sharpness("2", parsed) && parsed == 2.f, "maximum strength");
    check(xr_temporal_parse_sharpness(" 1.36  ", parsed), "parse decimal strength");
    close(parsed, 1.4f);

    Gpu gpu;
    Ref<ID3D11PixelShader> shader;
    auto code = compile(source("temporal_sharpen.ps"), "ps_5_0");
    hr(gpu.device->CreatePixelShader(code.data(),code.size(),nullptr,&shader.p), "sharpen shader");
    // Odd and one-pixel extents exercise clamped boundary taps and resize-sized inputs.
    for (auto size : {std::make_pair(1u,1u), std::make_pair(7u,5u), std::make_pair(16u,8u)})
    {
        const UINT w=size.first,h=size.second;
        Ref<ID3D11Texture2D> input, output;
        gpu.texture(input,DXGI_FORMAT_R32G32B32A32_FLOAT,w,h,D3D11_BIND_SHADER_RESOURCE);
        gpu.texture(output,DXGI_FORMAT_R32G32B32A32_FLOAT,w,h,D3D11_BIND_RENDER_TARGET);
        Ref<ID3D11ShaderResourceView> srv;
        Ref<ID3D11RenderTargetView> rtv;
        hr(gpu.device->CreateShaderResourceView(input.p,nullptr,&srv.p),"sharpen SRV");
        hr(gpu.device->CreateRenderTargetView(output.p,nullptr,&rtv.p),"sharpen RTV");
        for (int pattern=0;pattern<3;++pattern)
        {
            std::vector<float> image(w*h*4);
            for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x)
            {
                const UINT i=(y*w+x)*4;
                // Flat HDR, hard edge, and soft detail with signed/HDR channels.
                float v=pattern==0 ? 2.f : pattern==1 ? (x<w/2 ? 0.f : 4.f) :
                    float((x*3+y*7)%11)*0.25f;
                image[i]=v;image[i+1]=v*2.f;image[i+2]=v-1.f;image[i+3]=(x+y)%4*0.25f;
            }
            gpu.context->UpdateSubresource(input.p,0,nullptr,image.data(),w*16,0);
            for (float strength : {0.f,0.5f,1.f,2.f})
            {
                gpu.draw(shader.p,w,h,&rtv.p,1,nullptr,{srv.p},{strength,0,0,0});
                auto result=gpu.read(output.p);
                bool changed=false;
                // CPU reference of the luma RCAS lobe in temporal_sharpen.ps.
                const auto luma=[&](UINT px,UINT py){
                    const float* p=&image[(py*w+px)*4];
                    const float l=std::max(p[0],0.f)*.2126f+std::max(p[1],0.f)*.7152f+std::max(p[2],0.f)*.0722f;
                    return l/(1.f+l);};
                for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x)
                {
                    const UINT i=(y*w+x)*4;
                    close(result[i+3],image[i+3]);
                    const UINT yn=y?y-1:y, ys=y+1<h?y+1:y, xe=x+1<w?x+1:x, xw=x?x-1:x;
                    const float lums[]={luma(x,y),luma(x,yn),luma(x,ys),luma(xe,y),luma(xw,y)};
                    float mn=lums[0],mx=lums[0];
                    for(float l:lums){mn=std::min(mn,l);mx=std::max(mx,l);}
                    const float hit_min=mn/std::max(4.f*mx,1e-5f);
                    const float hit_max=(1.f-mx)/std::min(4.f*mn-4.f,-1e-5f);
                    const float noise=std::min(std::max(std::abs(.25f*(lums[1]+lums[2]+lums[3]+lums[4])-lums[0])/
                        std::max(mx-mn,1e-5f),0.f),1.f);
                    const float lobe=std::max(-(.25f-1.f/16.f),std::min(std::max(-hit_min,hit_max),0.f))*
                        std::min(std::max(strength,0.f),2.f)*.5f*(1.f-.5f*noise);
                    for (int c=0;c<3;++c)
                    {
                        const float center=image[i+c];
                        const float taps[]={image[(yn*w+x)*4+c],image[(ys*w+x)*4+c],
                            image[(y*w+xe)*4+c],image[(y*w+xw)*4+c]};
                        float low=center,high=center,sum=0;
                        for(float tap:taps){low=std::min(low,tap);high=std::max(high,tap);sum+=tap;}
                        const float expected=std::max(low,std::min(high,(lobe*sum+center)/(4.f*lobe+1.f)));
                        close(result[i+c],expected);
                        check(result[i+c]>=low && result[i+c]<=high,"bounded sharpening");
                        if (strength==0 || pattern==0) close(result[i+c],center);
                        changed |= std::abs(result[i+c]-center)>1e-4f;
                    }
                }
                if (pattern==2 && w>1 && strength>0) check(changed,"nonzero strength sharpens detail");
            }
        }
    }
    std::puts("temporal sharpness: production shader zero/flat/edge/HDR/alpha/bounds/resize readback passed");

    // Timestamp only the GPU filter and copy at a representative output size.
    // Binding/setup is outside the interval; this is an offline cost, not gameplay.
    constexpr UINT w=2560,h=1440,frames=64;
    Ref<ID3D11Texture2D> input,output;
    gpu.texture(input,DXGI_FORMAT_R8G8B8A8_UNORM,w,h,D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET);
    gpu.texture(output,DXGI_FORMAT_R8G8B8A8_UNORM,w,h,D3D11_BIND_RENDER_TARGET);
    Ref<ID3D11ShaderResourceView> srv;
    Ref<ID3D11RenderTargetView> rtv;
    hr(gpu.device->CreateShaderResourceView(input.p,nullptr,&srv.p),"timing SRV");
    hr(gpu.device->CreateRenderTargetView(output.p,nullptr,&rtv.p),"timing RTV");
    const float color[]={.25f,.5f,.75f,1};
    Ref<ID3D11RenderTargetView> initial;
    hr(gpu.device->CreateRenderTargetView(input.p,nullptr,&initial.p),"initial RTV");
    gpu.context->ClearRenderTargetView(initial.p,color);
    gpu.draw(shader.p,w,h,&rtv.p,1,nullptr,{srv.p},{1,0,0,0}); // warm pipeline/constant buffer
    Ref<ID3D11Query> disjoint,start,end;
    D3D11_QUERY_DESC q{D3D11_QUERY_TIMESTAMP_DISJOINT,0};
    hr(gpu.device->CreateQuery(&q,&disjoint.p),"disjoint query");
    q.Query=D3D11_QUERY_TIMESTAMP;
    hr(gpu.device->CreateQuery(&q,&start.p),"start query");
    hr(gpu.device->CreateQuery(&q,&end.p),"end query");
    gpu.context->Begin(disjoint.p);
    gpu.context->End(start.p);
    for(UINT frame=0;frame<frames;++frame)
    {
        gpu.context->OMSetRenderTargets(1,&rtv.p,nullptr);
        gpu.context->PSSetShaderResources(0,1,&srv.p);
        gpu.context->Draw(3,0);
        ID3D11ShaderResourceView* none=nullptr;
        gpu.context->PSSetShaderResources(0,1,&none);
        gpu.context->OMSetRenderTargets(0,nullptr,nullptr);
        gpu.context->CopyResource(input.p,output.p);
    }
    gpu.context->End(end.p);
    gpu.context->End(disjoint.p);
    gpu.context->Flush();
    auto wait=[&](ID3D11Query* query,void* data,UINT size) {
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        HRESULT result;
        while((result=gpu.context->GetData(query,data,size,0))==S_FALSE && std::chrono::steady_clock::now()<deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check(result==S_OK,"timestamp timeout/failure");
    };
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT timing{};
    UINT64 first=0,last=0;
    wait(disjoint.p,&timing,sizeof(timing));wait(start.p,&first,sizeof(first));wait(end.p,&last,sizeof(last));
    check(!timing.Disjoint && timing.Frequency>0 && last>first,"valid timestamps");
    std::printf("temporal sharpness offline GPU 2560x1440 strength=1 filter+copy %.4f ms/frame (%u frames); zero bypass has no pass/copy\n",
        double(last-first)*1000./double(timing.Frequency)/frames,frames);

    // Inline RCAS in temporal_world_composite.ps must match temporal_sharpen.ps + temporal_world_composite.ps(sharp=0).
    Ref<ID3D11PixelShader> world_composite;
    {
        auto wc_code = compile(world_composite_test_source(), "ps_5_0");
        hr(gpu.device->CreatePixelShader(wc_code.data(), wc_code.size(), nullptr, &world_composite.p), "world composite shader");
    }
    constexpr UINT sw = 8, sh = 4, cw = 16, ch = 8;
    std::vector<float> scene_img(cw * ch * 4), out_z(cw * ch), sc_z(sw * sh), sun_h(sw * sh * 4), fog_h(sw * sh * 4);
    for (UINT y = 0; y < ch; ++y) for (UINT x = 0; x < cw; ++x)
    {
        const UINT i = y * cw + x;
        float v = float((x * 5 + y * 9) % 13) * 0.25f;
        scene_img[i * 4 + 0] = v; scene_img[i * 4 + 1] = v * 1.3f; scene_img[i * 4 + 2] = v * 0.7f; scene_img[i * 4 + 3] = 1.f;
        out_z[i] = (x < cw / 2) ? 0.2f : 0.8f;
    }
    for (UINT y = 0; y < sh; ++y) for (UINT x = 0; x < sw; ++x)
    {
        const UINT i = y * sw + x;
        sc_z[i] = (x < sw / 2) ? 0.2f : 0.8f;
        sun_h[i * 4 + 0] = 0.05f; sun_h[i * 4 + 1] = 0.04f; sun_h[i * 4 + 2] = 0.02f; sun_h[i * 4 + 3] = 1.f;
        fog_h[i * 4 + 0] = 0.3f + 0.05f * x; fog_h[i * 4 + 1] = 0.35f; fog_h[i * 4 + 2] = 0.4f; fog_h[i * 4 + 3] = 0.35f;
    }
    Ref<ID3D11Texture2D> tc_in, tc_sharp, tc_out, tc_scz, tc_outz, tc_sun, tc_fog;
    gpu.texture(tc_in, DXGI_FORMAT_R32G32B32A32_FLOAT, cw, ch, D3D11_BIND_SHADER_RESOURCE, scene_img.data(), cw * 16);
    gpu.texture(tc_sharp, DXGI_FORMAT_R32G32B32A32_FLOAT, cw, ch, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET);
    gpu.texture(tc_out, DXGI_FORMAT_R32G32B32A32_FLOAT, cw, ch, D3D11_BIND_RENDER_TARGET);
    gpu.texture(tc_scz, DXGI_FORMAT_R32_FLOAT, sw, sh, D3D11_BIND_SHADER_RESOURCE, sc_z.data(), sw * 4);
    gpu.texture(tc_outz, DXGI_FORMAT_R32_FLOAT, cw, ch, D3D11_BIND_SHADER_RESOURCE, out_z.data(), cw * 4);
    gpu.texture(tc_sun, DXGI_FORMAT_R32G32B32A32_FLOAT, sw, sh, D3D11_BIND_SHADER_RESOURCE, sun_h.data(), sw * 16);
    gpu.texture(tc_fog, DXGI_FORMAT_R32G32B32A32_FLOAT, sw, sh, D3D11_BIND_SHADER_RESOURCE, fog_h.data(), sw * 16);
    Ref<ID3D11ShaderResourceView> v_in, v_sharp, v_scz, v_outz, v_sun, v_fog;
    Ref<ID3D11RenderTargetView> rtv_sharp, rtv_out;
    hr(gpu.device->CreateShaderResourceView(tc_in.p, nullptr, &v_in.p), "wc in SRV");
    hr(gpu.device->CreateShaderResourceView(tc_sharp.p, nullptr, &v_sharp.p), "wc sharp SRV");
    hr(gpu.device->CreateShaderResourceView(tc_scz.p, nullptr, &v_scz.p), "wc scz SRV");
    hr(gpu.device->CreateShaderResourceView(tc_outz.p, nullptr, &v_outz.p), "wc outz SRV");
    hr(gpu.device->CreateShaderResourceView(tc_sun.p, nullptr, &v_sun.p), "wc sun SRV");
    hr(gpu.device->CreateShaderResourceView(tc_fog.p, nullptr, &v_fog.p), "wc fog SRV");
    hr(gpu.device->CreateRenderTargetView(tc_sharp.p, nullptr, &rtv_sharp.p), "wc sharp RTV");
    hr(gpu.device->CreateRenderTargetView(tc_out.p, nullptr, &rtv_out.p), "wc out RTV");
    for (float strength : {0.f, 0.5f, 1.f, 2.f})
    {
        gpu.draw(shader.p, cw, ch, &rtv_sharp.p, 1, nullptr, {v_in.p}, {strength, 0, 0, 0});
        // Register order in world_composite cbuffer: jitter, params, temporal_sharpness, c_sunshafts
        const std::vector<float> two_pass = {
            0.02f, -0.03f, 0.f, 0.f,
            0.f, 1.f, 1.f / sw, 1.f / sh,
            0.f, 0.f, 0.f, 0.f,
            1.f, 1.f, 0.f, 1.f
        };
        gpu.draw(world_composite.p, cw, ch, &rtv_out.p, 1, nullptr, {v_sharp.p, v_scz.p, v_outz.p, v_sun.p, v_fog.p}, two_pass);
        auto expected = gpu.read(tc_out.p);
        const std::vector<float> merged = {
            0.02f, -0.03f, 0.f, 0.f,
            0.f, 1.f, 1.f / sw, 1.f / sh,
            strength, 0.f, 0.f, 0.f,
            1.f, 1.f, 0.f, 1.f
        };
        gpu.draw(world_composite.p, cw, ch, &rtv_out.p, 1, nullptr, {v_in.p, v_scz.p, v_outz.p, v_sun.p, v_fog.p}, merged);
        auto actual = gpu.read(tc_out.p);
        for (size_t idx = 0; idx < actual.size(); ++idx)
            close(actual[idx], expected[idx]);
    }
    std::puts("world composite inline RCAS: exact multi-strength parity with separate sharpen+composite passed");
}

// Exercise the mask shader, DXMT reconstruction and output sharpening on the same frames.
static void scaler_interaction_tests()
{
    constexpr unsigned w = 96, h = 64, ow = 144, oh = 96;
    constexpr unsigned rt = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    Gpu gpu;
    Ref<IMTLD3D11ContextExt2> ext;
    hr(gpu.context->QueryInterface(IID_IMTLD3D11ContextExt2, reinterpret_cast<void**>(&ext.p)), "temporal interface");
    auto shader = [&](Ref<ID3D11PixelShader>& result, const char* name) {
        auto bytes = compile(source(name), "ps_5_0");
        hr(gpu.device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &result.p), name);
    };
    Ref<ID3D11PixelShader> reactive, sharpen;
    shader(reactive, "temporal_reactive.ps");
    shader(sharpen, "temporal_sharpen.ps");
    Ref<ID3D11Texture2D> opaque, scene, depth, motion, mask, output, final;
    gpu.texture(opaque, DXGI_FORMAT_R8G8B8A8_UNORM, w, h, rt);
    gpu.texture(scene, DXGI_FORMAT_R8G8B8A8_UNORM, w, h, rt);
    gpu.texture(depth, DXGI_FORMAT_R32_TYPELESS, w, h, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL);
    gpu.texture(motion, DXGI_FORMAT_R16G16_FLOAT, w, h, rt);
    gpu.texture(mask, DXGI_FORMAT_R8_UNORM, w, h, rt);
    gpu.texture(output, DXGI_FORMAT_R8G8B8A8_UNORM, ow, oh, rt | D3D11_BIND_UNORDERED_ACCESS);
    gpu.texture(final, DXGI_FORMAT_R8G8B8A8_UNORM, ow, oh, rt);
    Ref<ID3D11ShaderResourceView> opaque_view, scene_view, depth_view, motion_view, reconstructed;
    auto srv = [&](ID3D11Texture2D* tex, Ref<ID3D11ShaderResourceView>& view) {
        hr(gpu.device->CreateShaderResourceView(tex, nullptr, &view.p), "scaler input");
    };
    srv(opaque.p, opaque_view); srv(scene.p, scene_view); srv(motion.p, motion_view); srv(output.p, reconstructed);
    D3D11_SHADER_RESOURCE_VIEW_DESC depth_desc{};
    depth_desc.Format = DXGI_FORMAT_R32_FLOAT;
    depth_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    depth_desc.Texture2D.MipLevels = 1;
    hr(gpu.device->CreateShaderResourceView(depth.p, &depth_desc, &depth_view.p), "depth input");
    Ref<ID3D11RenderTargetView> mask_rtv, final_rtv;
    hr(gpu.device->CreateRenderTargetView(mask.p, nullptr, &mask_rtv.p), "mask target");
    hr(gpu.device->CreateRenderTargetView(final.p, nullptr, &final_rtv.p), "sharpen target");
    std::vector<uint8_t> base(w*h*4), color(w*h*4);
    std::vector<float> z(w*h, 0.8f);
    std::vector<__fp16> mv(w*h*2, 0);
    for (unsigned y=0; y<8; ++y)
        std::fill_n(z.begin()+y*w, w, .01f);
    gpu.context->UpdateSubresource(depth.p, 0, nullptr, z.data(), w*sizeof(float), 0);
    MTL_TEMPORAL_UPSCALE_D3D11_DESC d{};
    // Poison old policy fields, then exercise exactly the production setup.
    d.AutoExposure=TRUE; d.DepthReversed=TRUE; d.PreExposure=.5f;
    d.MotionVectorInDisplayRes=TRUE;
    xr_temporal_configure_inputs(d,w,h,.125f,-.25f,true);
    check(!d.AutoExposure && !d.DepthReversed && !d.MotionVectorInDisplayRes &&
        d.PreExposure==1.f && !d.ExposureTexture && d.InReset &&
        d.MotionVectorScaleX==float(w) && d.MotionVectorScaleY==float(h) &&
        d.JitterOffsetX==.125f && d.JitterOffsetY==-.25f,
        "production input descriptor: positive scene scales, raw jitter, non-reversed depth, no auto exposure");
    xr_temporal_configure_inputs(d,w,h,0,0,true);
    d.Color=scene.p; d.Output=output.p; d.Depth=depth.p; d.MotionVector=motion.p;
    // Keep the same device and scaler caches across both orderings.
    std::vector<std::vector<float>> baseline[2];
    constexpr float strengths[] = {0.f, .1f, .2f, .3f, .6f};
    constexpr unsigned count = sizeof(strengths)/sizeof(strengths[0]);
    for (unsigned pass=0; pass<4*count; ++pass) {
        const unsigned variant = pass < 2*count ? pass : 4*count-1-pass;
        const bool masked = variant >= count;
        const float strength = strengths[variant%count];
        double edge=0, residual=0, variation=0;
        std::vector<float> previous;
        for (unsigned frame=0; frame<24; ++frame) {
            // A static slanted edge, a translating bar and a one-frame forward flash.
            d.JitterOffsetX = float(frame%4)*.25f-.375f;
            d.JitterOffsetY = float((frame*3)%4)*.25f-.375f;
            for (unsigned y=0; y<h; ++y) for (unsigned x=0; x<w; ++x) {
                const auto i=y*w+x;
                const float ramp=std::clamp(float(x)+d.JitterOffsetX-18.f-.12f*(y+d.JitterOffsetY),0.f,1.f);
                const bool moving = x >= 49+frame/2 && x < 55+frame/2;
                const uint8_t value=moving ? 195 : uint8_t(32+96*ramp);
                const bool flash=frame==12 && x>=68 && x<80 && y<40;
                for (unsigned c=0;c<3;++c) {
                    base[4*i+c]=value;
                    color[4*i+c]=flash ? 240 : value;
                }
                base[4*i+3]=color[4*i+3]=255;
                mv[2*i]=moving && frame>0 && frame%2==0 ? -1.f/w : 0.f;
            }
            gpu.context->UpdateSubresource(opaque.p,0,nullptr,base.data(),4*w,0);
            gpu.context->UpdateSubresource(scene.p,0,nullptr,color.data(),4*w,0);
            gpu.context->UpdateSubresource(motion.p,0,nullptr,mv.data(),4*w,0);
            if (masked) {
                gpu.draw(reactive.p,w,h,&mask_rtv.p,1,nullptr,
                    {opaque_view.p,scene_view.p,motion_view.p,depth_view.p},{2,0,.9f,0});
                auto values=gpu.read(mask.p);
                for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
                    const bool flash=frame==12 && x>=68 && x<80 && y>=8 && y<40;
                    const float expected=flash ? 2.f*(240.f/495.f-128.f/383.f) : 0.f;
                    check(std::abs(values[(y*w+x)*4]-expected)<=1.f/255, "reactive mask value");
                }
            }
            d.ReactiveMask=masked ? mask.p : nullptr;
            if (pass==3*count && frame==0) {
                d.InReset=FALSE;
                hr(ext->TemporalUpscale(&d),"warm-cache negative control");
                auto stale=gpu.read(output.p);
                float peak=0;
                for (size_t i=0;i<stale.size();++i)
                    peak=std::max(peak,std::abs(stale[i]-baseline[masked].front()[i]));
                std::printf("warm history vs reset first-frame max error=%.6f\n",peak);
            }
            d.InReset=frame==0;
            hr(ext->TemporalUpscale(&d),"reconstruct fixture");
            auto raw=gpu.read(output.p);
            auto& reference=baseline[masked];
            if (frame == reference.size()) reference.push_back(raw);
            else if (raw != reference.at(frame)) {
                float largest=0;
                for (size_t i=0;i<raw.size();++i)
                    largest=std::max(largest,std::abs(raw[i]-reference.at(frame)[i]));
                std::fprintf(stderr,"fixture pass=%u frame=%u max pre-sharpen difference=%.6f\n",pass,frame,largest);
                check(largest<=1.01f/255, "pre-sharpen reconstruction within one output code");
            }
            if (frame==8) {
                const auto dark=raw[(20*ow+8)*4], light=raw[(20*ow+80)*4];
                check(light-dark>.20f, "reconstruction preserves the slanted edge");
            }
            auto pixels=raw;
            if (strength>0) {
                gpu.draw(sharpen.p,ow,oh,&final_rtv.p,1,nullptr,{reconstructed.p},{strength,0,0,0});
                pixels=gpu.read(final.p);
            }
            for (unsigned y=18;y<48;++y) {
                for (unsigned x=22;x<44;++x) {
                    const auto i=(y*ow+x)*4;
                    if (frame>=16) {
                        edge+=pixels[i]>.164f && pixels[i]<.465f;
                        variation+=std::abs(pixels[i]-previous[i]);
                    }
                }
                if (frame==13) for (unsigned x=106;x<116;++x)
                    residual+=std::abs(pixels[(y*ow+x)*4]-128.f/255);
            }
            previous=std::move(pixels);
        }
        std::printf("mask=%d sharp=%.1f edge_width_px=%.3f flash_residual=%.5f edge_frame_delta=%.6f\n",
            masked,strength,edge/(30*8),residual/(30*10),variation/(30*22*8));
    }
}

int main()
{
	try { scaler_interaction_tests();queue_tests();gpu_tests();sharpness_tests();sharpen_routing_tests();std::puts("temporal composition: routing, lifetime, auxiliary alignment, occlusion and motion passed");return 0; }
	catch(const std::exception& e){std::fprintf(stderr,"temporal composition: %s\n",e.what());return 1;}
}
