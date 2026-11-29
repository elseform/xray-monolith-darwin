#include "stdafx.h"
#include "particle_effect.h"
#include <atomic>

using namespace PAPI;

xrCriticalSection ParticleEffect::mParticleRemoveCS;

ParticleEffect::ParticleEffect(int mp)
{
	owner = 0;
	param = 0;
	b_cb = 0;
	d_cb = 0;
	p_count = 0;
	max_particles = mp;
	particles_allocated = max_particles;
	particles = xr_alloc<Particle>(max_particles);
}

ParticleEffect::~ParticleEffect()
{
	xr_free(particles);
}

int ParticleEffect::Resize(u32 max_count)
{
	static_assert(std::atomic_ref<u32>::required_alignment <= alignof(u32));
	std::atomic_ref<u32> ref_count(p_count);

	// Reducing max
	if (particles_allocated >= max_count)
	{
		max_particles = max_count;

		// May have to kill particles.
		u32 cur = ref_count.load(std::memory_order_relaxed);
		while (cur > max_particles)
		{
			if (ref_count.compare_exchange_weak(cur, max_particles, std::memory_order_acq_rel, std::memory_order_relaxed))
				break;
		}

		return max_count;
	}

	// Allocate particles.
	Particle* new_particles = xr_alloc<Particle>(max_count);

	u32 cur = ref_count.load(std::memory_order_acquire);
	std::copy(particles, particles + cur, new_particles);
	xr_free(particles);

	particles = new_particles;

	max_particles = max_count;
	particles_allocated = max_count;
	return max_count;
}

void ParticleEffect::Remove(int i)
{
	static_assert(std::atomic_ref<u32>::required_alignment <= alignof(u32));
	std::atomic_ref<u32> ref_count(p_count);

	u32 cur_count = ref_count.load(std::memory_order_relaxed);
	while (cur_count > 0)
	{
		if (ref_count.compare_exchange_weak(cur_count, cur_count - 1, std::memory_order_acq_rel, std::memory_order_relaxed))
		{
			u32 last_idx = cur_count - 1;
			Particle& m = particles[i];
			if (d_cb)
				d_cb(owner, param, m, i);

			if ((u32)i != last_idx)
				m = particles[last_idx];
			return;
		}
	}
}

BOOL ParticleEffect::Add(const pVector& pos, const pVector& posB,
	const pVector& size, const pVector& rot, const pVector& vel, u32 color,
	const float age, u16 frame, u16 flags)
{
	static_assert(std::atomic_ref<u32>::required_alignment <= alignof(u32));
	std::atomic_ref<u32> ref_count(p_count);

	// Write the particle before publishing it: readers iterate [0, p_count).
	u32 idx = ref_count.load(std::memory_order_acquire);
	for (;;)
	{
		if (idx >= max_particles)
			return FALSE;

		Particle& P = particles[idx];
		P.pos 		= pos;
		P.posI		= pos;
		P.posB 		= posB;
		P.size 		= size;
		P.sizeI 	= size;
		P.rot.x 	= rot.x;
		P.rotI.x 	= rot.x;
		P.vel 		= vel;
		P.velI 		= vel;
		const float f = float(1.0) / float(255.0);
		P.colorA = f * ((color >> 24) & 0xff);
		P.colorR = f * ((color >> 16) & 0xff);
		P.colorG = f * ((color >> 8) & 0xff);
		P.colorB = f * ((color >> 0) & 0xff);
		P.age = age;
		P.frame = frame;
		P.flags.assign(flags);

		// Retry at the new end if a concurrent Add/Remove moved it.
		if (ref_count.compare_exchange_weak(idx, idx + 1, std::memory_order_release, std::memory_order_acquire))
			break;
	}

	if (b_cb)
		b_cb(owner, param, particles[idx], idx);

	return TRUE;
}