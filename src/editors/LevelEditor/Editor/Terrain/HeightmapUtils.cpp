#include "stdafx.h"
#include "HeightmapUtils.h"
#include <atomic>

void XRay::Editor::HeightmapUtils::GenerateMeshByHeightmap(const SHeightMap& Heightmap, CEditableObject* OutMesh, int ScaleY)
{
	if (!Heightmap.Data || Heightmap.Width < 2 || Heightmap.Height < 2 || !OutMesh)
	{
		Msg("! Invalid heightmap data or output mesh");
		return;
	}

	CEditableMesh* Mesh = new CEditableMesh(OutMesh);
	OutMesh->AppendMesh(Mesh);

	const u32 Width = Heightmap.Width;
	const u32 Height = Heightmap.Height;
	constexpr float SizeHM = 512;

	xr_vector<Fvector> Vertices;
	Vertices.resize(Width * Height);

	std::atomic<float> minY(FLT_MAX);
	std::atomic<float> maxY(-FLT_MAX);

	const float StepHM = SizeHM / (Width - 1);
	constexpr float HalfHM = SizeHM / 2.0f;

	xr_vector<u8> IsHoleVertex(Width * Height, 0);

	// Параллельное заполнение вершин
	xr_parallel_for(u32(0), Height, [&](u32 z) 
	{
		for (u32 x = 0; x < Width; x++)
		{
			float h = Heightmap.GetHeight(x, z);

			Fvector V;
			V.x = -(x * StepHM - HalfHM);
			V.z = (z * StepHM - HalfHM);
			V.y = h * ScaleY;
			Vertices[z * Width + x] = V;

			if (h <= 0.0f)
			{
				IsHoleVertex[z * Width + x] = true;
			}
			else
			{
				float currentMinY = minY.load();
				while (V.y < currentMinY && !minY.compare_exchange_weak(currentMinY, V.y)) {}

				float currentMaxY = maxY.load();
				while (V.y > currentMaxY && !maxY.compare_exchange_weak(currentMaxY, V.y)) {}
			}
		}
	});

	xr_vector<st_Face> Faces;
	const u32 QuadsX = Width - 1;
	const u32 QuadsZ = Height - 1;
	Faces.resize(QuadsX * QuadsZ * 2); // Резервируем с запасом

	float centerY = (minY.load() + maxY.load()) * 0.5f;

	// Параллельная нормализация высот
	xr_parallel_for(u32(0), Vertices.size(), [&](u32 i)
	{
		Vertices[i].y -= centerY;
	});

	// Параллельное создание граней
	xr_atomic_u32 faceCounter(0);
	xr_parallel_for(u32(0), QuadsZ, [&](u32 z)
	{
		for (u32 x = 0; x < QuadsX; x++)
		{
			const u32 V0 = z * Width + x;
			const u32 V1 = z * Width + x + 1;
			const u32 V2 = (z + 1) * Width + x;
			const u32 V3 = (z + 1) * Width + x + 1;

			if (IsHoleVertex[V0] || IsHoleVertex[V1] || IsHoleVertex[V2] || IsHoleVertex[V3])
				continue;

			u32 faceIndex = faceCounter.fetch_add(2);

			// Первый треугольник
			st_Face Face1;
			Face1.pv[0].pindex = V0;
			Face1.pv[1].pindex = V1;
			Face1.pv[2].pindex = V2;
			Faces[faceIndex] = Face1;

			// Второй треугольник
			st_Face Face2;
			Face2.pv[0].pindex = V1;
			Face2.pv[1].pindex = V3;
			Face2.pv[2].pindex = V2;
			Faces[faceIndex + 1] = Face2;
		}
	});

	Faces.resize(faceCounter);

	Mesh->Create
	(
		Faces.data(),
		static_cast<u32>(Faces.size()),
		Vertices.data(),
		static_cast<u32>(Vertices.size()),
		nullptr,
		0
	);

	st_VMap* mainUvMap = new st_VMap("Texture", vmtUV, false);
	const float uvStepX = 1.0f / (Width - 1);
	const float uvStepZ = 1.0f / (Height - 1);

	for (u32 z = 0; z < Height; z++)
	{
		for (u32 x = 0; x < Width; x++)
		{
			Fvector2 uv;
			uv.x = 1.f - float(x) * uvStepX;
			uv.y = 1.f - float(z) * uvStepZ;

			mainUvMap->appendUV(uv);
		}
	}
	Mesh->m_VMaps.push_back(mainUvMap);

	Mesh->m_VMRefs.resize
	(
		Vertices.size());
		xr_parallel_for(u32(0), static_cast<u32>(Vertices.size()), [&](u32 vertIdx)
		{
			st_VMapPtLst& vmref = Mesh->m_VMRefs[vertIdx];
			vmref.count = 1; // Один UV-слой на вершину
			vmref.pts = xr_alloc<st_VMapPt>(1);
			vmref.pts[0].vmap_index = 0;  // Индекс нашей UV-карты
			vmref.pts[0].index = vertIdx; // UV = индексу вершины
		}
	);

	for (u32 faceIdx = 0; faceIdx < Faces.size(); ++faceIdx)
	{
		for (u32 j = 0; j < 3; ++j)
		{
			// Ссылаемся на VMRef соответствующей вершины
			Mesh->m_Faces[faceIdx].pv[j].vmref = Faces[faceIdx].pv[j].pindex;
		}
	}

	CSurface* Surface = Mesh->GetSurfaceByFaceID(0);
	Surface->SetName("terrain");
	Surface->SetShader("levels\\zaton_earth");
	Surface->SetShaderXRLC("default");
	Surface->SetGameMtl("materials\\earth");
	Surface->SetTexture("terrain\\terrain_mp_atp");
	Surface->SetVMap("Texture");
	Surface->SetFVF(D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1);
	Surface->OnDeviceCreate();

	IntVec FaceIndices(Faces.size());
	for (u32 i = 0; i < Faces.size(); ++i)
		FaceIndices[i] = i;

	Mesh->Surfaces()[Surface] = FaceIndices;

	Mesh->GenerateFNormals();
	Mesh->GenerateVNormals(nullptr, true);
	Mesh->GenerateAdjacency();
	OutMesh->UpdateBox();

	Msg("Terrain mesh created successfully: %d vertices, %d faces", Vertices.size(), Faces.size());
}

void XRay::Editor::HeightmapUtils::GenerateHeightmapByMesh(CEditableObject*, const xr_string&)
{
	Msg("! Generating heightmaps from meshes is unavailable in the native editor.");
}
