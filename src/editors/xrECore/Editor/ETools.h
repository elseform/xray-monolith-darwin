#pragma once

#include "../../xrCDB/xrCDB.h"
#include "../../xrCDB/xrXRC.h"

namespace ETOOLS
{
	inline CDB::Collector* create_collector() { return new CDB::Collector(); }
	inline void destroy_collector(CDB::Collector*& M) { xr_delete(M); }
	inline void collector_add_face_d(CDB::Collector* CL, const Fvector& v0, const Fvector& v1, const Fvector& v2, u32 dummy)
	{
		CL->add_face_D(v0, v1, v2, dummy);
	}
	inline void collector_add_face_pd(CDB::Collector* CL, const Fvector& v0, const Fvector& v1, const Fvector& v2, u32 dummy, float eps = EPS)
	{
		CL->add_face_packed_D(v0, v1, v2, dummy, eps);
	}

	inline CDB::CollectorPacked* create_collectorp(const Fbox& bb, int apx_vertices = 5000, int apx_faces = 5000)
	{
		return new CDB::CollectorPacked(bb, apx_vertices, apx_faces);
	}
	inline void destroy_collectorp(CDB::CollectorPacked*& M) { xr_delete(M); }
	inline void collectorp_add_face_d(CDB::CollectorPacked* CL, const Fvector& v0, const Fvector& v1, const Fvector& v2, u32 dummy)
	{
		CL->add_face_D(v0, v1, v2, dummy, u32(-1));
	}

	inline CDB::MODEL* create_model(Fvector* V, int Vcnt, CDB::TRI* T, int Tcnt)
	{
		CDB::MODEL* M = new CDB::MODEL();
		M->build(V, Vcnt, T, Tcnt);
		return M;
	}
	inline CDB::MODEL* create_model_cl(CDB::Collector* CL)
	{
		return create_model(CL->getV(), (int)CL->getVS(), CL->getT(), (int)CL->getTS());
	}
	inline CDB::MODEL* create_model_clp(CDB::CollectorPacked* CL)
	{
		return create_model(CL->getV(), (int)CL->getVS(), CL->getT(), (int)CL->getTS());
	}
	inline void destroy_model(CDB::MODEL*& M) { xr_delete(M); }

	inline CDB::RESULT* r_begin() { return XRC.r_begin(); }
	inline CDB::RESULT* r_end() { return XRC.r_end(); }
	inline int r_count() { return XRC.r_count(); }
	inline void ray_options(u32 flags) { XRC.ray_options(flags); }
	inline void box_options(u32 flags) { XRC.box_options(flags); }

	inline void ray_query(const CDB::MODEL* m_def, const Fvector& r_start, const Fvector& r_dir, float r_range)
	{
		XRC.ray_query(m_def, r_start, r_dir, r_range);
	}

	inline void ray_query_m(const Fmatrix& inv_parent, const CDB::MODEL* m_def, const Fvector& r_start, const Fvector& r_dir, float r_range)
	{
		Fvector S, D;
		inv_parent.transform_tiny(S, r_start);
		inv_parent.transform_dir(D, r_dir);
		XRC.ray_query(m_def, S, D, r_range);
	}

	inline void box_query(const CDB::MODEL* m_def, const Fvector& b_center, const Fvector& b_dim)
	{
		XRC.box_query(m_def, b_center, b_dim);
	}

	inline void box_query_m(const Fmatrix& inv_parent, const CDB::MODEL* m_def, const Fbox& src)
	{
		Fbox dest;
		dest.xform(src, inv_parent);
		Fvector c, d;
		dest.getcenter(c);
		dest.getradius(d);
		XRC.box_query(m_def, c, d);
	}

	using pb_callback = void (*)(void* user_data, float& val);
	void SimplifyCubeMap(u32* src_data, u32 src_width, u32 src_height, u32* dst_data, u32 dst_width, u32 dst_height, float sample_factor = 1.f, pb_callback cb = 0, void* pb_data = 0);
}
