#pragma once
#include "native_geometry_job.h"

#ifdef __cplusplus
extern "C" {
#endif
void buzz_geometry_update_run(spu_context* ctx, void (*driver)(spu_context*), const buzz_geometry_job_functions* functions);
void buzz_geometry_update_ring(spu_context* ctx, buzz_geometry_job_fn reference, buzz_geometry_job_fn native);
void buzz_geometry_update_reserve_lane(spu_context* ctx, u128 command);
void buzz_geometry_update_register_lane(spu_context* ctx);
int buzz_geometry_update_active(const spu_context* ctx);
void buzz_geometry_update_indices(spu_context* ctx);
void buzz_geometry_update_vertices(spu_context* ctx);
#ifdef __cplusplus
}
#endif
