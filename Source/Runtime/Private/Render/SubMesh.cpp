// Copyright(c) 2017 POLYGONTEK
// 
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
// 
// http://www.apache.org/licenses/LICENSE-2.0
// 
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "Precompiled.h"
#include "Render/Render.h"
#include "RenderInternal.h"
#include "SIMD/SIMD.h"
#include "Core/Heap.h"
#include "meshoptimizer.h"

BE_NAMESPACE_BEGIN

int SubMesh::Allocated() const {
    int size = 0;

    if (verts) {
        size += sizeof(verts[0]) * numVerts;
    }
    if (indexes) {
        size += sizeof(indexes[0]) * numIndexes;
    }
    if (dominantTris) {
        size += sizeof(dominantTris[0]) * numVerts;
    }
    if (edges) {
        size += sizeof(edges[0]) * numEdges;
    }
    if (vertexCache) {
        size += sizeof(BufferCache);
    }
    if (indexCache) {
        size += sizeof(BufferCache);
    }

    size += static_cast<int>(lods.Allocated());
    for (const LOD &lod : lods) {
        size += static_cast<int>(lod.indexes.Allocated());
    }

    if (lodIndexCaches) {
        size += lods.Count() * sizeof(BufferCache);
    }

    return size;
}

void SubMesh::AllocSubMesh(int numVerts, int numIndexes) {
    static int subMeshCounter = 0;

    this->alloced                   = true;
    this->normalsCalculated         = false;
    this->tangentsCalculated        = false;
    this->edgesCalculated           = false;

    this->type                      = Mesh::Type::Reference;
    this->refSubMesh                = nullptr;
    this->subMeshIndex              = subMeshCounter++;

    this->numVerts                  = numVerts;
    this->verts                     = (VertexGenericLit *)Mem_Alloc16(sizeof(VertexGenericLit) * numVerts);
    this->numMirroredVerts          = 0;
    this->mirroredVerts             = nullptr;

    this->numIndexes                = numIndexes;
    this->indexes                   = (VertIndex *)Mem_Alloc16(sizeof(VertIndex) * numIndexes);

    this->dominantTris              = nullptr;
    this->numEdges                  = 0;
    this->edges                     = nullptr;
    this->edgeIndexes               = nullptr;

    this->numJointWeights           = 0;
    this->jointWeights              = nullptr;
    this->jointWeightVerts          = nullptr;

    this->vertWeights               = nullptr;
    this->gpuSkinningEnabled        = false;
    this->gpuSkinningVersionIndex   = 0;

    this->vertexCache               = (BufferCache *)Mem_ClearedAlloc(sizeof(BufferCache));
    this->indexCache                = (BufferCache *)Mem_ClearedAlloc(sizeof(BufferCache));
}

void SubMesh::AllocInstantiatedSubMesh(const SubMesh *ref, int meshType) {
    assert(ref->type == Mesh::Type::Reference);

    this->alloced                   = true;
    this->normalsCalculated         = ref->normalsCalculated;
    this->tangentsCalculated        = ref->tangentsCalculated;
    this->edgesCalculated           = ref->edgesCalculated;

    this->type                      = meshType;
    this->refSubMesh                = static_cast<const SubMesh *>(ref);
    this->subMeshIndex              = refSubMesh->subMeshIndex;

    this->numVerts                  = ref->numVerts;
    this->numMirroredVerts          = ref->numMirroredVerts;
    this->mirroredVerts             = ref->mirroredVerts;

    this->numIndexes                = ref->numIndexes;
    this->indexes                   = ref->indexes;

    this->dominantTris              = ref->dominantTris;
    this->numEdges                  = ref->numEdges;
    this->edges                     = ref->edges;
    this->edgeIndexes               = ref->edgeIndexes;

    this->numJointWeights           = ref->numJointWeights;
    this->jointWeights              = ref->jointWeights;
    this->jointWeightVerts          = ref->jointWeightVerts;

    this->vertWeights               = ref->vertWeights;
    this->gpuSkinningEnabled        = (ref->vertWeights && meshType == Mesh::Type::Skinned) ? true : false;
    this->gpuSkinningVersionIndex   = ref->gpuSkinningVersionIndex;

    this->aabb                      = ref->aabb;

    if (this->type == Mesh::Type::Static || this->gpuSkinningEnabled) {
        this->verts                 = ref->verts;

        this->vertexCache           = ref->vertexCache;
        this->indexCache            = ref->indexCache;
    } else if (this->type == Mesh::Type::Dynamic) {
        this->verts                 = (VertexGenericLit *)Mem_Alloc16(sizeof(VertexGenericLit) * ref->numVerts);

        this->vertexCache           = (BufferCache *)Mem_ClearedAlloc(sizeof(BufferCache));
        this->indexCache            = (BufferCache *)Mem_ClearedAlloc(sizeof(BufferCache));

        simdProcessor->Memcpy(this->verts, ref->verts, sizeof(VertexGenericLit) * ref->numVerts);
    } else {
        assert(0);
        this->verts                 = ref->verts;

        this->vertexCache           = nullptr;
        this->indexCache            = nullptr;
    }
}

void SubMesh::FreeSubMesh() {
    if (!alloced) {
        return;
    }

    alloced = false;
    FreeLODIndexCaches();
    lods.Clear();

    if (type == Mesh::Type::Reference) {
        if (vertexCache->buffer != Graphics::NullBuffer) {
            graphics.DestroyBuffer(vertexCache->buffer);
            vertexCache->buffer = Graphics::NullBuffer;
        }

        if (indexCache->buffer != Graphics::NullBuffer) {
            graphics.DestroyBuffer(indexCache->buffer);
            indexCache->buffer = Graphics::NullBuffer;
        }

        Mem_AlignedFree(verts);
        Mem_AlignedFree(mirroredVerts);
        Mem_AlignedFree(indexes);
        Mem_AlignedFree(dominantTris);
        Mem_AlignedFree(edges);
        Mem_AlignedFree(edgeIndexes);
        Mem_AlignedFree(jointWeights);
        Mem_AlignedFree(jointWeightVerts);
        Mem_AlignedFree(vertWeights);

        Mem_Free(vertexCache);
        Mem_Free(indexCache);
        return;
    }

    if (type == Mesh::Type::Dynamic || (type == Mesh::Type::Skinned && !gpuSkinningEnabled)) {
        Mem_AlignedFree(verts);
        Mem_Free(vertexCache);
        Mem_Free(indexCache);
    }
}

void SubMesh::FreeLODIndexCaches() {
    if (!lodIndexCaches) {
        return;
    }

    for (int i = 0; i < lods.Count(); i++) {
        if (lodIndexCaches[i].buffer != Graphics::NullBuffer) {
            graphics.DestroyBuffer(lodIndexCaches[i].buffer);
        }
    }
    Mem_Free(lodIndexCaches);
    lodIndexCaches = nullptr;
}

void SubMesh::CopyFrom(const SubMesh *other) {
    if (!alloced) {
        BE_ERRLOG("SubMesh::CopyFrom: Should be allocated first");
        return;
    }

    if (numVerts != other->numVerts || numIndexes != other->numIndexes) {
        BE_ERRLOG("SubMesh::CopyFrom: different verts and indices count with source sub mesh");
        return;
    }

    tangentsCalculated = other->tangentsCalculated;
    normalsCalculated = other->normalsCalculated;
    edgesCalculated = false;

    simdProcessor->Memcpy(verts, other->verts, sizeof(verts[0]) * other->numVerts);
    simdProcessor->Memcpy(indexes, other->indexes, sizeof(indexes[0]) * other->numIndexes);
    if (type == Mesh::Type::Reference) {
        FreeLODIndexCaches();
        lods = other->refSubMesh ? other->refSubMesh->lods : other->lods;
    }
}

const BufferCache *SubMesh::CacheStaticDataToGpu(int lodLevel) {
    assert(lodLevel >= 0 && lodLevel < NumLODs());

    // Fill in static vertex buffer.
    if (!bufferCacheManager.IsCached(vertexCache)) {
        int sizeVerts = sizeof(VertexGenericLit) * numVerts;

        // Write vertex weights after vertex data in the vertex buffer.
        if (vertWeights) {//surfSpace->def->state.joints && useGpuSkinning) {
            int sizeVertsAligned = AlignUp(sizeVerts, 32);
            int sizeWeights = VertexWeightSize() * numVerts;
            int size = sizeVertsAligned + sizeWeights;
            
            bufferCacheManager.AllocStaticVertex(size, nullptr, vertexCache);

            graphics.BindBuffer(Graphics::BufferType::Vertex, vertexCache->buffer);
            byte *ptr = (byte *)graphics.MapBuffer(vertexCache->buffer, Graphics::BufferLockMode::WriteOnly);

            simdProcessor->Memcpy(ptr, (const byte *)verts, sizeVerts);
            simdProcessor->Memcpy(ptr + sizeVertsAligned, (const byte *)vertWeights, sizeWeights);

            if (!graphics.UnmapBuffer(vertexCache->buffer)) {
                BE_WARNLOG("Error unmapping buffer\n");
            }
        } else {
            bufferCacheManager.AllocStaticVertex(sizeVerts, verts, vertexCache);
        }
    }

    BufferCache *lodIndexCache = indexCache;
    if (lodLevel > 0) {
        // 인스턴스마다 버퍼를 만들지 않고 참조 메시의 LOD 캐시를 공유한다.
        const SubMesh *source = refSubMesh ? refSubMesh : this;
        if (!source->lodIndexCaches) {
            source->lodIndexCaches = (BufferCache *)Mem_ClearedAlloc(source->lods.Count() * sizeof(BufferCache));
        }
        lodIndexCache = &source->lodIndexCaches[lodLevel - 1];
    }

    // Fill in the requested LOD index buffer; the vertex buffer is shared across all LODs.
    if (!bufferCacheManager.IsCached(lodIndexCache)) {
        bufferCacheManager.AllocStaticIndex(NumIndexes(lodLevel) * sizeof(VertIndex), Indexes(lodLevel), lodIndexCache);
    }
    return lodIndexCache;
}

static void TransformJointWeightedVerts(VertexGenericLit *verts, const int numVerts, const Mat3x4 *joints, const Vec4 *weights, const int *index) {
    const byte *jointsPtr = (const byte *)joints;
    Vec3 v;
    int i, j;

    for (j = i = 0; i < numVerts; i++) {
        v = (*((const Mat3x4 *)(jointsPtr + index[j * 2 + 0])) * weights[j]).ToVec3();
        while (index[j * 2 + 1] == 0) {
            j++;
            v += (*((const Mat3x4 *)(jointsPtr + index[j * 2 + 0])) * weights[j]).ToVec3();
        }

        j++;

        verts[i].xyz = v;
    }
}

void SubMesh::CacheDynamicDataToGpu(const Mat3x4 *joints, const Material *material) {
    if (bufferCacheManager.IsCached(vertexCache)) {
        return;
    }

    if (joints && jointWeightVerts) {
        TransformJointWeightedVerts(verts, numVerts, joints, jointWeightVerts, reinterpret_cast<const int *>(jointWeights));
    }

    // NOTE: No need normals and tangents for VertexGeneric
#if 0
    bool unsmoothedTangents = (material->GetFlags() & Material::Flag::UnsmoothTangents) ? true : false;

    ComputeTangents(true, unsmoothedTangents);

    FixMirroredVerts();
#endif

    // Fill in dynamic vertex buffer
    bufferCacheManager.AllocVertex(numVerts, sizeof(VertexGenericLit), verts, vertexCache);

#if 1
    int filledVertexCount = vertexCache->offset / sizeof(VertexGenericLit);

    // Fill in dynamic index buffer
    bufferCacheManager.AllocIndex(numIndexes, sizeof(VertIndex), nullptr, indexCache);

    VertIndex *dst_idxptr = (VertIndex *)bufferCacheManager.MapIndexBuffer(indexCache);
    VertIndex *src_idxptr = indexes;

    for (int i = 0; i < numIndexes; i += 3, dst_idxptr += 3, src_idxptr += 3) {
        dst_idxptr[0] = filledVertexCount + src_idxptr[0];
        dst_idxptr[1] = filledVertexCount + src_idxptr[1];
        dst_idxptr[2] = filledVertexCount + src_idxptr[2];
    }

    bufferCacheManager.UnmapIndexBuffer(indexCache);
#else
    // Fill in static index buffer.
    if (!bufferCacheManager.IsCached(indexCache)) {
        bufferCacheManager.AllocStaticIndex(numIndexes * sizeof(VertIndex), indexes, indexCache);
    }
#endif
}

void SubMesh::SplitMirroredVerts() {
    Vec3        tangents[2];
    float       handedness;

    static const VertIndex invalidIndex = std::numeric_limits<VertIndex>::max();
    float *vertHandednesses = (float *)_alloca16(sizeof(float) * numVerts);
    VertIndex *mirroredVertsIndexMap = (VertIndex *)_alloca16(sizeof(VertIndex) * numVerts);
    VertIndex *mirroredVertsIndexes = (VertIndex *)_alloca16(sizeof(VertIndex) * numVerts);

    VertexGenericLit *dupVerts = (VertexGenericLit *)Mem_Alloc16(sizeof(VertexGenericLit) * numVerts);

    for (int i = 0; i < numVerts; i++) {
        vertHandednesses[i] = 0;
        mirroredVertsIndexMap[i] = invalidIndex;
    }

    numMirroredVerts = 0;

    for (int i = 0; i < numIndexes; i += 3) {
        int i0 = indexes[i];
        int i1 = indexes[i + 1];
        int i2 = indexes[i + 2];

        assert(i0 >= 0 && i0 < numVerts);
        assert(i1 >= 0 && i1 < numVerts);
        assert(i2 >= 0 && i2 < numVerts);

        R_TangentsFromTriangle(verts[i0].xyz, verts[i1].xyz, verts[i2].xyz, 
            verts[i0].GetTexCoord(), verts[i1].GetTexCoord(), verts[i2].GetTexCoord(), 
            tangents[0], tangents[1], &handedness);

        for (int k = 0; k < 3; k++) {
            VertIndex idx = indexes[i + k];

            if (vertHandednesses[idx] == 0) {
                vertHandednesses[idx] = handedness;
            } else if (vertHandednesses[idx] != handedness && mirroredVertsIndexMap[idx] == invalidIndex) { // handedness 가 다르고 mirrored 버텍스가 없다면, 새 버텍스를 만든다
                // mirrored vertex index 심기
                indexes[i + k] = numVerts + numMirroredVerts; 

                dupVerts[numMirroredVerts] = verts[idx];

                mirroredVertsIndexes[numMirroredVerts] = idx;
                mirroredVertsIndexMap[idx] = numMirroredVerts;

                numMirroredVerts++;
            }
        }
    }

    if (numMirroredVerts > 0) {
        VertexGenericLit *newVerts = (VertexGenericLit *)Mem_Alloc16(sizeof(VertexGenericLit) * (numVerts + numMirroredVerts));

        simdProcessor->Memcpy(newVerts, verts, sizeof(VertexGenericLit) * numVerts);
        simdProcessor->Memcpy(newVerts + numVerts, dupVerts, sizeof(VertexGenericLit) * numMirroredVerts);

        VertIndex *newMirroredVerts = (VertIndex *)Mem_Alloc16(sizeof(VertIndex) * numMirroredVerts);
        simdProcessor->Memcpy(newMirroredVerts, mirroredVertsIndexes, sizeof(VertIndex) * numMirroredVerts);

        if (numJointWeights > 0) {
            int numAppendedJointWeights = 0;

            int k = 0;
            for (int i = 0; i < numVerts; i++) {
                if (mirroredVertsIndexMap[i] != invalidIndex) {
                    numAppendedJointWeights++;
                }

                while (jointWeights[k].nextVertOffset == 0) {
                    k++;
                    if (mirroredVertsIndexMap[i] != invalidIndex) {
                        numAppendedJointWeights++;
                    }
                }

                k++;
            }

            JointWeight *newJointWeights = (JointWeight *)Mem_Alloc16(sizeof(JointWeight) * (numJointWeights + numAppendedJointWeights));
            simdProcessor->Memcpy(newJointWeights, jointWeights, sizeof(JointWeight) * numJointWeights);

            Vec4 *newJointWeightVerts = (Vec4 *)Mem_Alloc16(sizeof(Vec4) * (numJointWeights + numAppendedJointWeights));
            simdProcessor->Memcpy(newJointWeightVerts, jointWeightVerts, sizeof(Vec4) * numJointWeights);

            int newJointWeightIndex = numJointWeights;
            int jointWeightIndex;

            for (int i = 0; i < numMirroredVerts; i++) {
                jointWeightIndex = 0;

                for (int k = 0; k < numVerts; k++) {
                    if (k == mirroredVertsIndexes[i]) {
                        break;
                    }

                    while (jointWeights[jointWeightIndex].nextVertOffset == 0) {
                        jointWeightIndex++;
                    }

                    jointWeightIndex++;
                }

                while (jointWeights[jointWeightIndex].nextVertOffset == 0) {
                    newJointWeights[newJointWeightIndex] = jointWeights[jointWeightIndex];
                    newJointWeightVerts[newJointWeightIndex] = jointWeightVerts[jointWeightIndex];
                    newJointWeightIndex++;
                    jointWeightIndex++;
                }

                newJointWeights[newJointWeightIndex] = jointWeights[jointWeightIndex];
                newJointWeightVerts[newJointWeightIndex] = jointWeightVerts[jointWeightIndex];
                newJointWeightIndex++;


            }

            Mem_AlignedFree(jointWeights);
            Mem_AlignedFree(jointWeightVerts);

            jointWeights        = newJointWeights;
            jointWeightVerts    = newJointWeightVerts;
            numJointWeights     = numJointWeights + numAppendedJointWeights;
        }

        if (vertWeights) {
            int vertexWeightSize = VertexWeightSize();
            void *newVertWeights = (void *)Mem_Alloc16(vertexWeightSize * (numVerts + numMirroredVerts));
            simdProcessor->Memcpy(newVertWeights, vertWeights, vertexWeightSize * numVerts);

            for (int i = 0; i < numMirroredVerts; i++) {
                memcpy((byte *)newVertWeights + vertexWeightSize * (numVerts + i), (byte *)vertWeights + vertexWeightSize * mirroredVertsIndexes[i], vertexWeightSize);
            }

            Mem_AlignedFree(vertWeights);

            vertWeights = newVertWeights;
        }

        Mem_AlignedFree(verts);

        verts           = newVerts;
        numVerts        = numVerts + numMirroredVerts;
        mirroredVerts   = newMirroredVerts;
    }

    Mem_AlignedFree(dupVerts);
}

void SubMesh::FixMirroredVerts() {
    VertexGenericLit *v0 = &verts[numVerts - numMirroredVerts];

    for (int i = 0; i < numMirroredVerts; i++, v0++) {
        VertexGenericLit *v1 = &verts[mirroredVerts[i]];

        // NOTE: should we normalize this ?
        //v0->normal += v1->normal;
        //v1->normal = v0->normal;
    }
}

void SubMesh::ComputeAABB() {
    aabb.Clear();
    for (int i = 0; i < numVerts; i++) {
        aabb.AddPoint(verts[i].xyz);
    }
}

// Compute area weighted average of the normals
void SubMesh::ComputeNormals() {
    if (normalsCalculated) {
        return;
    }

    Vec3 *tempNormals = (Vec3 *)Mem_Alloc16(numVerts * sizeof(Vec3));

    for (int i = 0; i < numVerts; i++) {
        tempNormals[i] = Vec3::zero;
    }

    for (int i = 0; i < numIndexes; i += 3) {
        int i0 = indexes[i];
        int i1 = indexes[i + 1];
        int i2 = indexes[i + 2];

        const VertexGenericLit &v0 = verts[i0];
        const VertexGenericLit &v1 = verts[i1];
        const VertexGenericLit &v2 = verts[i2];

        const Vec3 side0 = v1.xyz - v0.xyz;
        const Vec3 side1 = v2.xyz - v0.xyz;

        Vec3 faceNormal = side0.Cross(side1);

        tempNormals[i0] += faceNormal;
        tempNormals[i1] += faceNormal;
        tempNormals[i2] += faceNormal;
    }

    for (int i = 0; i < numVerts; i++) {
        tempNormals[i].Normalize();
        verts[i].SetNormalAndResetTangentFrame(tempNormals[i]);
    }

    Mem_AlignedFree(tempNormals);

    normalsCalculated = true;
}

static void R_DeriveTangentsWithoutNormals(VertexGenericLit *verts, const int numVerts, const VertIndex *indexes, const int numIndexes) {
    int numTris = numIndexes / 3;

    Vec3 *triangleTangents = (Vec3 *)Mem_Alloc16(numTris * sizeof(Vec3));
    Vec3 *triangleBitangents = (Vec3 *)Mem_Alloc16(numTris * sizeof(Vec3));

    // Calculate tangent vectors for each face in isolation
    for (int i = 0; i < numIndexes; i += 3) {
        int triIndex = i / 3;

        int v0 = indexes[i + 0];
        int v1 = indexes[i + 1];
        int v2 = indexes[i + 2];

        const VertexGenericLit &a = verts[v0];
        const VertexGenericLit &b = verts[v1];
        const VertexGenericLit &c = verts[v2];

        const Vec2 aST = a.GetTexCoord();
        const Vec2 bST = b.GetTexCoord();
        const Vec2 cST = c.GetTexCoord();

        Vec3 baXYZ;
        baXYZ[0] = b.xyz[0] - a.xyz[0];
        baXYZ[1] = b.xyz[1] - a.xyz[1];
        baXYZ[2] = b.xyz[2] - a.xyz[2];

        Vec3 caXYZ;
        caXYZ[0] = c.xyz[0] - a.xyz[0];
        caXYZ[1] = c.xyz[1] - a.xyz[1];
        caXYZ[2] = c.xyz[2] - a.xyz[2];

        Vec2 baST;
        baST[0] = bST[0] - aST[0];
        baST[1] = bST[1] - aST[1];

        Vec2 caST;
        caST[0] = cST[0] - aST[0];
        caST[1] = cST[1] - aST[1];

        // area sign bit
        const float area = baST[0] * caST[1] - baST[1] * caST[0]; // determinant
        if (Math::Abs(area) < 1e-20f) {
            triangleTangents[triIndex] = Vec3::zero;
            triangleBitangents[triIndex] = Vec3::zero;
            continue;
        }

        float inva = (area < 0.0f) ? -1.0f : 1.0f;  // was = 1.0f / area;

        Vec3 tangent;
        tangent[0] = inva * (baXYZ[0] * caST[1] - caXYZ[0] * baST[1]);
        tangent[1] = inva * (baXYZ[1] * caST[1] - caXYZ[1] * baST[1]);
        tangent[2] = inva * (baXYZ[2] * caST[1] - caXYZ[2] * baST[1]);
        tangent.Normalize();

        triangleTangents[triIndex] = tangent;

        Vec3 bitangent;
        bitangent[0] = inva * (caXYZ[0] * baST[0] - baXYZ[0] * caST[0]);
        bitangent[1] = inva * (caXYZ[1] * baST[0] - baXYZ[1] * caST[0]);
        bitangent[2] = inva * (caXYZ[2] * baST[0] - baXYZ[2] * caST[0]);
        bitangent.Normalize();

        triangleBitangents[triIndex] = bitangent;
    }

    Vec3 *vertexTangents = (Vec3 *)Mem_Alloc16(numVerts * sizeof(Vec3));
    Vec3 *vertexBitangents = (Vec3 *)Mem_Alloc16(numVerts * sizeof(Vec3));

    // Clear the tangents
    for (int i = 0; i < numVerts; i++) {
        vertexTangents[i] = Vec3::zero;
        vertexBitangents[i] = Vec3::zero;
    }

    // Sum up the neighbors
    for (int i = 0; i < numIndexes; i += 3) {
        int triIndex = i / 3;

        // For each vertex on this face
        for (int j = 0; j < 3; j++) {
            int index = indexes[i + j];

            vertexTangents[index] += triangleTangents[triIndex];
            vertexBitangents[index] += triangleBitangents[triIndex];
        }
    }

    // Project the summed vectors onto the normal plane and normalize.
    // The tangent vectors will not necessarily be orthogonal to each
    // other, but they will be orthogonal to the surface normal.
    for (int i = 0; i < numVerts; i++) {
        Vec3 normal = verts[i].GetNormal();
        normal.Normalize();

        vertexTangents[i].ProjectOnPlane(normal);
        vertexTangents[i].Normalize();

        vertexBitangents[i].ProjectOnPlane(normal);
        vertexBitangents[i].Normalize();
    }

    for (int i = 0; i < numVerts; i++) {
        verts[i].SetTangentFrame(verts[i].GetNormal(), vertexTangents[i], vertexBitangents[i]);
    }

    Mem_AlignedFree(vertexTangents);
    Mem_AlignedFree(vertexBitangents);
    Mem_AlignedFree(triangleTangents);
    Mem_AlignedFree(triangleBitangents);
}

static void R_DeriveNormalsAndTangents(VertexGenericLit *verts, const int numVerts, const VertIndex *indexes, const int numIndexes) {
    Vec3 *vertexNormals = (Vec3 *)Mem_Alloc16(numVerts * sizeof(Vec3));
    Vec3 *vertexTangents = (Vec3 *)Mem_Alloc16(numVerts * sizeof(Vec3));
    Vec3 *vertexBitangents = (Vec3 *)Mem_Alloc16(numVerts * sizeof(Vec3));

    memset(vertexNormals, 0, numVerts * sizeof(Vec3));
    memset(vertexTangents, 0, numVerts * sizeof(Vec3));
    memset(vertexBitangents, 0, numVerts * sizeof(Vec3));

    for (int i = 0; i < numIndexes; i += 3) {
        int v0 = indexes[i + 0];
        int v1 = indexes[i + 1];
        int v2 = indexes[i + 2];

        const VertexGenericLit &a = verts[v0];
        const VertexGenericLit &b = verts[v1];
        const VertexGenericLit &c = verts[v2];

        const Vec2 aST = a.GetTexCoord();
        const Vec2 bST = b.GetTexCoord();
        const Vec2 cST = c.GetTexCoord();

        Vec3 baXYZ;
        baXYZ[0] = b.xyz[0] - a.xyz[0];
        baXYZ[1] = b.xyz[1] - a.xyz[1];
        baXYZ[2] = b.xyz[2] - a.xyz[2];

        Vec3 caXYZ;
        caXYZ[0] = c.xyz[0] - a.xyz[0];
        caXYZ[1] = c.xyz[1] - a.xyz[1];
        caXYZ[2] = c.xyz[2] - a.xyz[2];

        Vec2 baST;
        baST[0] = bST[0] - aST[0];
        baST[1] = bST[1] - aST[1];

        Vec2 caST;
        caST[0] = cST[0] - aST[0];
        caST[1] = cST[1] - aST[1];

        // normal
        Vec3 normal;
        normal[0] = caXYZ[2] * baXYZ[1] - caXYZ[1] * baXYZ[2];
        normal[1] = caXYZ[0] * baXYZ[2] - caXYZ[2] * baXYZ[0];
        normal[2] = caXYZ[1] * baXYZ[0] - caXYZ[0] * baXYZ[1];

        const float f0 = Math::InvSqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);

        normal.x *= f0;
        normal.y *= f0;
        normal.z *= f0;

        // area sign bit
        float area = baST[0] * caST[1] - baST[1] * caST[0]; // determinant
        uint32_t signBit = (*(uint32_t *)&area) & (1 << 31);

        // tangent
        Vec3 tangent;
        tangent[0] = baXYZ[0] * caST[1] - caXYZ[0] * baST[1];
        tangent[1] = baXYZ[1] * caST[1] - caXYZ[1] * baST[1];
        tangent[2] = baXYZ[2] * caST[1] - caXYZ[2] * baST[1];

        const float f1 = Math::InvSqrt(tangent.x * tangent.x + tangent.y * tangent.y + tangent.z * tangent.z);
        *(uint32_t *)&f1 ^= signBit;

        tangent.x *= f1;
        tangent.y *= f1;
        tangent.z *= f1;

        // bitangent
        Vec3 bitangent;
        bitangent[0] = caXYZ[0] * baST[0] - baXYZ[0] * caST[0];
        bitangent[1] = caXYZ[1] * baST[0] - baXYZ[1] * caST[0];
        bitangent[2] = caXYZ[2] * baST[0] - baXYZ[2] * caST[0];

        const float f2 = Math::InvSqrt(bitangent.x * bitangent.x + bitangent.y * bitangent.y + bitangent.z * bitangent.z);
        *(uint32_t *)&f2 ^= signBit;

        bitangent.x *= f2;
        bitangent.y *= f2;
        bitangent.z *= f2;

        vertexNormals[v0] += normal;
        vertexTangents[v0] += tangent;
        vertexBitangents[v0] += bitangent;

        vertexNormals[v1] += normal;
        vertexTangents[v1] += tangent;
        vertexBitangents[v1] += bitangent;

        vertexNormals[v2] += normal;
        vertexTangents[v2] += tangent;
        vertexBitangents[v2] += bitangent;
    }

    // Project the summed vectors onto the normal plane and normalize.
    // The tangent vectors will not necessarily be orthogonal to each
    // other, but they will be orthogonal to the surface normal.
    for (int i = 0; i < numVerts; i++) {
        const float normalScale = Math::InvSqrt(vertexNormals[i].LengthSqr());
        vertexNormals[i].x *= normalScale;
        vertexNormals[i].y *= normalScale;
        vertexNormals[i].z *= normalScale;

        vertexTangents[i].ProjectOnPlane(vertexNormals[i]);
        vertexBitangents[i].ProjectOnPlane(vertexNormals[i]);

        const float tangentScale = Math::InvSqrt(vertexTangents[i].LengthSqr());
        vertexTangents[i].x *= tangentScale;
        vertexTangents[i].y *= tangentScale;
        vertexTangents[i].z *= tangentScale;

        const float bitangentScale = Math::InvSqrt(vertexBitangents[i].LengthSqr());
        vertexBitangents[i].x *= bitangentScale;
        vertexBitangents[i].y *= bitangentScale;
        vertexBitangents[i].z *= bitangentScale;
    }

    // compress the normals and tangents
    for (int i = 0; i < numVerts; i++) {
        verts[i].SetTangentFrame(vertexNormals[i], vertexTangents[i], vertexBitangents[i]);
    }

    Mem_AlignedFree(vertexNormals);
    Mem_AlignedFree(vertexTangents);
    Mem_AlignedFree(vertexBitangents);
}

// Derives the normal and orthogonal tangent vectors for the triangle vertices.
// For each vertex the normal and tangent vectors are derived from a single dominant triangle.
//#define DERIVE_UNSMOOTHED_BITANGENT

static void R_DeriveUnsmoothedNormalsAndTangents(VertexGenericLit *verts, const DominantTri *dominantTris, const int numVerts) {
    for (int i = 0; i < numVerts; i++) {
        float d0, d1, d2, d3, d4;
        float d5, d6, d7, d8, d9;
        float s0, s1, s2;
        float n0, n1, n2;
        float t0, t1, t2;
        float t3, t4, t5;

        const DominantTri &dt = dominantTris[i];

        VertexGenericLit *a = verts + i;
        VertexGenericLit *b = verts + dt.v2;
        VertexGenericLit *c = verts + dt.v3;

        const Vec2 aST = a->GetTexCoord();
        const Vec2 bST = b->GetTexCoord();
        const Vec2 cST = c->GetTexCoord();

        d0 = b->xyz[0] - a->xyz[0];
        d1 = b->xyz[1] - a->xyz[1];
        d2 = b->xyz[2] - a->xyz[2];
        d3 = bST[0] - aST[0];
        d4 = bST[1] - aST[1];

        d5 = c->xyz[0] - a->xyz[0];
        d6 = c->xyz[1] - a->xyz[1];
        d7 = c->xyz[2] - a->xyz[2];
        d8 = cST[0] - aST[0];
        d9 = cST[1] - aST[1];

        s0 = dt.normalizationScale[0];
        s1 = dt.normalizationScale[1];
        s2 = dt.normalizationScale[2];

        n0 = s2 * (d7 * d1 - d6 * d2);
        n1 = s2 * (d5 * d2 - d7 * d0);
        n2 = s2 * (d6 * d0 - d5 * d1);

        t0 = s0 * (d0 * d9 - d4 * d5);
        t1 = s0 * (d1 * d9 - d4 * d6);
        t2 = s0 * (d2 * d9 - d4 * d7);

#ifndef DERIVE_UNSMOOTHED_BITANGENT
        t3 = s1 * (d3 * d5 - d0 * d8);
        t4 = s1 * (d3 * d6 - d1 * d8);
        t5 = s1 * (d3 * d7 - d2 * d8);
#else
        t3 = s1 * (n2 * t1 - n1 * t2);
        t4 = s1 * (n0 * t2 - n2 * t0);
        t5 = s1 * (n1 * t0 - n0 * t1);
#endif

        a->SetTangentFrame(Vec3(n0, n1, n2), Vec3(t0, t1, t2), Vec3(t3, t4, t5));
    }
}

void SubMesh::ComputeDominantTris() {
    if (!dominantTris) {
        dominantTris = (DominantTri *)Mem_Alloc16(sizeof(DominantTri) * numVerts);
    }

    // Compute the dominant triangles for each vertices
    // The dominant triangle should have most larger surface area among the adjacent triangles of a vertex
    for (int i = 0; i < numVerts; i++) {
        float dominantTriArea = -1.0f;
        VertIndex dominantTriVertex2 = -1;
        VertIndex dominantTriVertex3 = -1;

        for (int j = 0; j < numIndexes; j += 3) {
            if (indexes[j] == i || indexes[j+1] == i || indexes[j+2] == i) {
                Vec3 p0 = verts[indexes[j+1]].xyz - verts[indexes[j]].xyz;
                Vec3 p1 = verts[indexes[j+2]].xyz - verts[indexes[j]].xyz;

                // Compute the surface area of a triangle
                //float area = p0.Cross(p1).Length() * 0.5f; // original version
                float area = p0.Cross(p1).LengthSqr(); // low cost version

                if (area > dominantTriArea) {
                    dominantTriArea = area;

                    if (indexes[j] == i) {
                        dominantTriVertex2 = indexes[j + 1];
                        dominantTriVertex3 = indexes[j + 2];
                    } else if (indexes[j+1] == i) {
                        dominantTriVertex2 = indexes[j + 2];
                        dominantTriVertex3 = indexes[j];
                    } else {
                        dominantTriVertex2 = indexes[j];
                        dominantTriVertex3 = indexes[j + 1];
                    }
                }
            }
        }

        // Now dominantTri is [i, dominantTriVertex2, dominantTriVertex3]
        if (dominantTriVertex2 == -1 || dominantTriVertex3 == -1) {
            BE_FATALERROR("SubMesh::ComputeDominantTris: dominant triangle is not exist");
        }

        dominantTris[i].v2 = dominantTriVertex2;
        dominantTris[i].v3 = dominantTriVertex3;

        VertexGenericLit *a = &verts[i];
        VertexGenericLit *b = &verts[dominantTriVertex2];
        VertexGenericLit *c = &verts[dominantTriVertex3];

        const Vec2 aST = a->GetTexCoord();
        const Vec2 bST = b->GetTexCoord();
        const Vec2 cST = c->GetTexCoord();

        Vec3 side0 = b->xyz - a->xyz;
        Vec3 side1 = c->xyz - a->xyz;

        float ds1 = bST[0] - aST[0];
        float dt1 = bST[1] - aST[1];

        float ds2 = cST[0] - aST[0];
        float dt2 = cST[1] - aST[1];

        // We just need determinant sign because tangents vectors should be normalized
        float det = ds1 * dt2 - ds2 * dt1;
        uint32_t signBit = (*(uint32_t *)&det) & (1 << 31);

        Vec3 t0;
        t0.x = dt2 * side0.x - dt1 * side1.x;
        t0.y = dt2 * side0.y - dt1 * side1.y;
        t0.z = dt2 * side0.z - dt1 * side1.z;

        const float f0 = Math::InvSqrt(t0.LengthSqr());
        *(uint32_t *)&f0 ^= signBit;
        dominantTris[i].normalizationScale[0] = f0;

        Vec3 t1;
        t1.x = ds1 * side1.x - ds2 * side0.x;
        t1.y = ds1 * side1.y - ds2 * side0.y;
        t1.z = ds1 * side1.z - ds2 * side0.z;

        const float f1 = Math::InvSqrt(t1.LengthSqr());
        *(uint32_t *)&f1 ^= signBit;
        dominantTris[i].normalizationScale[1] = f1;

        Vec3 n;
        n.x = side0.y * side1.z - side0.z * side1.y;
        n.y = side0.z * side1.x - side0.x * side1.z;
        n.z = side0.x * side1.y - side0.y * side1.x;

        const float f2 = Math::InvSqrt(n.LengthSqr());
        dominantTris[i].normalizationScale[2] = f2;
    }
}

void SubMesh::ComputeTangents(bool includeNormals, bool useUnsmoothedTangents) {
    if (tangentsCalculated) {
        return;
    }

    if (useUnsmoothedTangents) {
        ComputeDominantTris();
        R_DeriveUnsmoothedNormalsAndTangents(verts, dominantTris, numVerts);
        normalsCalculated = true;
    } else if (!includeNormals) {
        R_DeriveTangentsWithoutNormals(verts, numVerts, (const VertIndex *)indexes, numIndexes);
    } else {
        R_DeriveNormalsAndTangents(verts, numVerts, (const VertIndex *)indexes, numIndexes);
        normalsCalculated = true;
    }

    tangentsCalculated = true;
}

// Assumes each edge is shared by at most two triangles.
void SubMesh::ComputeEdges() {
    if (edgesCalculated) {
        return;
    }

    if (numVerts == 0 || numIndexes == 0) {
        assert(0);
        return;
    }

    // Temporary edge buffer to compute real 'edges'.
    // Maximum edge count is same as index count (if all triangles are separated).
    // But we need one more space for 0'th edge for dummy (not used).
    Edge *tempEdges = (Edge *)Mem_Alloc16((numIndexes + 1) * sizeof(Edge));
    memset(&tempEdges[0], 0, sizeof(Edge));

    // Edge's vertex index v0 to the edge index table.
    int32_t *indexToEdgeIndex = (int32_t *)Mem_Alloc16(numVerts * sizeof(indexToEdgeIndex[0]));
    memset(indexToEdgeIndex, -1, numVerts * sizeof(int32_t));

    // Vertices might have many edges.
    int32_t *edgeChain = (int32_t *)Mem_Alloc16((numIndexes + 1) * sizeof(edgeChain[0]));

    // Edge indexes.
    edgeIndexes = (int32_t *)Mem_Alloc16(numIndexes * sizeof(edgeIndexes[0]));

    Edge triEdges[3];
    int numTempEdges = 1;
    int numDisjunctiveEdges = 0;

    for (int i = 0; i < numIndexes; i += 3) {
        // Vertex indexes for a current triangle.
        const VertIndex *indexesForTri = indexes + i;
        // Current triangle index.
        const int32_t triIndex = i / 3;

        const int32_t i0 = indexesForTri[0];
        const int32_t i1 = indexesForTri[1];
        const int32_t i2 = indexesForTri[2];

        // Ordering to small index comes first.
        int32_t s = INT32_SIGNBITSET(i1 - i0);
        triEdges[0].v[0] = indexesForTri[s];
        triEdges[0].v[1] = indexesForTri[s^1];
        s = INT32_SIGNBITSET(i2 - i1) + 1;
        triEdges[1].v[0] = indexesForTri[s];
        triEdges[1].v[1] = indexesForTri[s^3];
        s = INT32_SIGNBITSET(i2 - i0) << 1;
        triEdges[2].v[0] = indexesForTri[s];
        triEdges[2].v[1] = indexesForTri[s^2];

        for (int j = 0; j < 3; j++) {
            Edge &edge = triEdges[j];

            const int32_t v0 = edge.v[0]; // current edge's smaller vertex index
            const int32_t v1 = edge.v[1]; // current edge's bigger vertex index

            const unsigned int order = (v0 == indexesForTri[j] ? 0 : 1);

            // Find the shared edge.
            int currentEdgeIndex = indexToEdgeIndex[v0];
            while (currentEdgeIndex >= 0) {
                if (tempEdges[currentEdgeIndex].v[1] == v1) {
                    break;
                }
                currentEdgeIndex = edgeChain[currentEdgeIndex];
            }

            // Add new edge if no shared edge is found or two edges are already shared.
            if (currentEdgeIndex < 0 || tempEdges[currentEdgeIndex].t[order] != -1) {
                if (currentEdgeIndex >= 0) {
                    numDisjunctiveEdges++;
                }

                // Add an edge to the temporary edge buffer.
                edge.t[0] = edge.t[1] = -1;
                currentEdgeIndex = numTempEdges;
                tempEdges[numTempEdges++] = edge;

                // Update edge chain for later use.
                edgeChain[currentEdgeIndex] = indexToEdgeIndex[v0];
                indexToEdgeIndex[v0] = currentEdgeIndex;
            }

            // Update a triangle index of an edge.
            //assert(tempEdges[currentEdgeIndex].t[order] == -1);
            tempEdges[currentEdgeIndex].t[order] = triIndex;

            // Update an edge index.
            edgeIndexes[i + j] = (order == 0 ? currentEdgeIndex : -currentEdgeIndex);
        }
    }

    // Warning output for two or more shared edges.
    if (numDisjunctiveEdges > 0) {
        BE_WARNLOG("%i disjunctive edges found\n", numDisjunctiveEdges);
    }

    numEdges = numTempEdges;
    edges = (Edge *)Mem_Alloc16(sizeof(Edge) * numEdges);
    simdProcessor->Memcpy(edges, tempEdges, sizeof(Edge) * numEdges);

    // Cleans up temporary memory
    Mem_AlignedFree(indexToEdgeIndex);
    Mem_AlignedFree(edgeChain);
    Mem_AlignedFree(tempEdges);

    edgesCalculated = true;
}

int SubMesh::FindEdge(int32_t v1, int32_t v2) const {
    if (!edgesCalculated) {
        return false;
    }

    bool ascendingOrder = v1 < v2;
    int32_t minVertexIndex, maxVertexIndex;
    if (ascendingOrder) {
        minVertexIndex = v1;
        maxVertexIndex = v2;
    } else {
        minVertexIndex = v2;
        maxVertexIndex = v1;
    }

    for (int edgeIndex = 1; edgeIndex < numEdges; edgeIndex++) {
        const Edge *edge = &edges[edgeIndex];

        if (edge->v[0] == minVertexIndex &&
            edge->v[1] == maxVertexIndex) {
            // Returns negative edge index if and if only first vertex index is larger than second one.
            return ascendingOrder ? edgeIndex : -edgeIndex;
        }
    }

    return 0;
}

bool SubMesh::IsClosed() const {
    if (!edgesCalculated) {
        return false;
    }

    // All the edges should have two adjacent triangles if the mesh is closed
    for (int edgeIndex = 1; edgeIndex < numEdges; edgeIndex++) {
        const Edge *edge = &edges[edgeIndex];

        if (edge->t[0] < 0 ||
            edge->t[1] < 0) {
            return false;
        }
    }
    return true;
}

bool SubMesh::IsIntersectLine(const Vec3 &start, const Vec3 &end, bool ignoreBackFace) const {
    if (!edgesCalculated) {
        return false;
    }

    Ray ray;
    ray.origin = start;
    ray.dir = end - start;
    ray.dir.Normalize();

    return IntersectRay(ray, ignoreBackFace);
}

bool SubMesh::IntersectRay(const Ray &ray, bool ignoreBackFace, float *hitDist, Vec3 *hitNormal) const {
    if (!edgesCalculated) {
        return false;
    }

    float minDist = Math::BigNumber;
    Vec3 minDistNormal = Vec3::unitX;

    byte *sidedness = (byte *)_alloca(numEdges * sizeof(byte));

    Pluecker rayPl, pl;
    rayPl.SetFromRay(ray.origin, ray.dir);

    // ray sidedness for edges
    for (int i = 0; i < numEdges; i++) {
        const Vec3& p0 = verts[edges[i].v[1]].xyz;
        const Vec3& p1 = verts[edges[i].v[0]].xyz;
        pl.SetFromLine(p0, p1);
        float d = pl.PermutedInnerProduct(rayPl);
        sidedness[i] = (byte)IEEE_FLT_SIGNBITSET(d);
    }

    Plane plane;

    // test triangles
    for (int i = 0; i < numIndexes; i += 3) {
#if 0
        const int32_t i0 = indexes[i + 0];
        const int32_t i1 = indexes[i + 1];
        const int32_t i2 = indexes[i + 2];

        const int32_t e0 = FindEdge(i0, i1);
        const int32_t e1 = FindEdge(i1, i2);
        const int32_t e2 = FindEdge(i2, i0);
#else
        const int32_t e0 = edgeIndexes[i + 0];
        const int32_t e1 = edgeIndexes[i + 1];
        const int32_t e2 = edgeIndexes[i + 2];
#endif
        const int32_t s0 = sidedness[Math::Abs(e0)] ^ INT32_SIGNBITSET(e0);
        const int32_t s1 = sidedness[Math::Abs(e1)] ^ INT32_SIGNBITSET(e1);
        const int32_t s2 = sidedness[Math::Abs(e2)] ^ INT32_SIGNBITSET(e2);

        if ((s0 & s1 & s2) || (!ignoreBackFace && !(s0 | s1 | s2))) {
            const Vec3 &v0 = verts[indexes[i + 0]].xyz;
            const Vec3 &v1 = verts[indexes[i + 1]].xyz;
            const Vec3 &v2 = verts[indexes[i + 2]].xyz;
            plane.SetFromPoints(v0, v1, v2);

            float d;
            if (plane.IntersectRay(ray, false, &d)) {
                if (!hitDist && !hitNormal) {
                    return true;
                }

                if (d < minDist) {
                    minDist = d;
                    minDistNormal = plane.normal;
                }
            }
        }
    }

    if (minDist == Math::BigNumber) {
        return false;
    }

    if (hitDist) {
        *hitDist = minDist;
    }
    if (hitNormal) {
        *hitNormal = minDistNormal;
    }
    return true;
}

float SubMesh::CalculateVolume() const {
    float intg = 0;

    for (int i = 0; i < numIndexes; i += 3) {
        const Vec3 &a = verts[indexes[i]].xyz;
        const Vec3 &b = verts[indexes[i + 1]].xyz;
        const Vec3 &c = verts[indexes[i + 2]].xyz;

        const Vec3 side0 = b - a;
        const Vec3 side1 = c - a;

        const float crx = side0.y * side1.z - side0.z * side1.y;

        intg += crx * (a.x + b.x + c.x);
    }

    return intg / 6.0f;
}

static void Moment01SubExpressions(float w0, float w1, float w2, float &f1, float &f2) {
    const float temp0 = w0 + w1;
    const float temp1 = w0 * w0;
    const float temp2 = temp1 + w1 * temp0;
    f1 = temp0 + w2;
    f2 = temp2 + w2 * f1;
}

const Vec3 SubMesh::CalculateCentroid() const {
#if defined(ENABLE_SIMD4_INTRIN)
    const simd4f multipliers = { 1.0f / 6.0f, 1.0f / 24.0f, 1.0f / 24.0f, 1.0f / 24.0f };
    const simd4b mask = { false, true, true, true };

    simd4f mintg = setzero_ps();

    for (int i = 0; i < numIndexes; i += 3) {
        simd4f a = loadu_ps(verts[indexes[i]].xyz);
        simd4f b = loadu_ps(verts[indexes[i + 1]].xyz);
        simd4f c = loadu_ps(verts[indexes[i + 2]].xyz);

        simd4f side0 = b - a;
        simd4f side1 = c - a;

        simd4f cr = cross_ps(side0, side1);

        simd4f temp0 = a + b;
        simd4f temp1 = a * a;
        simd4f temp2 = madd_ps(b, temp0, temp1);

        simd4f f1 = c + temp0;
        simd4f f2 = madd_ps(c, f1, temp2);

        temp0 = shuffle_ps<0, 0, 1, 2>(cr);
        temp1 = select_ps(f1, shuffle_ps<0, 0, 1, 2>(f2), mask);

        mintg = madd_ps(temp0, temp1, mintg);
    }

    mintg = mintg * multipliers;

    ALIGN_AS16 float intg[4];
    store_ps(mintg, intg);

    const float invVolume = 1.0f / intg[0];

    Vec3 centroid;
    centroid.x = intg[1] * invVolume;
    centroid.y = intg[2] * invVolume;
    centroid.z = intg[3] * invVolume;

    return centroid;
#else
    float intg[4] = { 0, 0, 0, 0 };
    const float multipliers[2] = { 1.0f/6.0f, 1.0f/24.0f };
    float f1x, f1y, f1z, f2x, f2y, f2z;

    for (int i = 0; i < numIndexes; i += 3) {
        const Vec3 &a = verts[indexes[i]].xyz;
        const Vec3 &b = verts[indexes[i + 1]].xyz;
        const Vec3 &c = verts[indexes[i + 2]].xyz;

        const Vec3 side0 = b - a;
        const Vec3 side1 = c - a;

        const Vec3 cr = side0.Cross(side1);

        Moment01SubExpressions(a.x, b.x, c.x, f1x, f2x);
        Moment01SubExpressions(a.y, b.y, c.y, f1y, f2y);
        Moment01SubExpressions(a.z, b.z, c.z, f1z, f2z);

        intg[0] += cr.x * f1x;
        intg[1] += cr.x * f2x;
        intg[2] += cr.y * f2y;
        intg[3] += cr.z * f2z;
    }

    intg[0] *= multipliers[0];
    intg[1] *= multipliers[1];
    intg[2] *= multipliers[1];
    intg[3] *= multipliers[1];

    const float invVolume = 1.0f / intg[0];

    Vec3 centroid;
    centroid.x = intg[1] * invVolume;
    centroid.y = intg[2] * invVolume;
    centroid.z = intg[3] * invVolume;

    return centroid;
#endif
}

static void Moment012SubExpressions(float w0, float w1, float w2, float &f1, float &f2, float &f3, float &g0, float &g1, float &g2) {
    float temp0 = w0 + w1;
    float temp1 = w0 * w0;
    float temp2 = temp1 + w1 * temp0;
    f1 = temp0 + w2;
    f2 = temp2 + w2 * f1;
    f3 = w0 * temp1 + w1 * temp2 + w2 * f2;
    g0 = f2 + w0 * (f1 + w0);
    g1 = f2 + w1 * (f1 + w1);
    g2 = f2 + w2 * (f1 + w2);
}

const Mat3 SubMesh::CalculateInertiaTensor(const Vec3 &centroid, float mass) const {
#if defined(ENABLE_SIMD4_INTRIN)
    const simd4f multipliers1 = { 1.0f / 60.0f, 1.0f / 60.0f, 1.0f / 60.0f, 0.0f };
    const simd4f multipliers2 = { 1.0f / 120.0f, 1.0f / 120.0f, 1.0f / 120.0f, 0.0f };

    simd4f mintg1 = setzero_ps();
    simd4f mintg2 = setzero_ps();

    for (int i = 0; i < numIndexes; i += 3) {
        simd4f a = loadu_ps(verts[indexes[i]].xyz);
        simd4f b = loadu_ps(verts[indexes[i + 1]].xyz);
        simd4f c = loadu_ps(verts[indexes[i + 2]].xyz);

        simd4f side0 = b - a;
        simd4f side1 = c - a;

        simd4f cr = cross_ps(side0, side1);

        simd4f temp0 = a + b;
        simd4f temp1 = a * a;
        simd4f temp2 = madd_ps(b, temp0, temp1);

        simd4f f1 = c + temp0;
        simd4f f2 = madd_ps(c, f1, temp2);
        simd4f f3 = a * temp1 + b * temp2 + c * f2;
        simd4f g0 = madd_ps(f1 + a, a, f2);
        simd4f g1 = madd_ps(f1 + b, b, f2);
        simd4f g2 = madd_ps(f1 + c, c, f2);

        temp0 = shuffle_ps<1, 2, 0, 3>(a) * g0;
        temp1 = shuffle_ps<1, 2, 0, 3>(b) * g1;
        temp2 = shuffle_ps<1, 2, 0, 3>(c) * g2;

        mintg1 = madd_ps(cr, f3, mintg1);
        mintg2 = cr * (temp0 + temp1 + temp2);
    }

    mintg1 = mintg1 * multipliers1;
    mintg2 = mintg2 * multipliers2;

    ALIGN_AS16 float intg1[4];
    ALIGN_AS16 float intg2[4];
    store_ps(mintg1, intg1);
    store_ps(mintg2, intg2);

    Mat3 inertia;
    inertia[0][0] = intg1[1] + intg1[2] - mass * (centroid.y * centroid.y + centroid.z * centroid.z);
    inertia[1][1] = intg1[0] + intg1[2] - mass * (centroid.z * centroid.z + centroid.x * centroid.x);
    inertia[2][2] = intg1[0] + intg1[1] - mass * (centroid.x * centroid.x + centroid.y * centroid.y);
    inertia[0][1] = -(intg2[0] - mass * centroid.x * centroid.y);
    inertia[1][2] = -(intg2[1] - mass * centroid.y * centroid.z);
    inertia[0][2] = -(intg2[2] - mass * centroid.z * centroid.x);
    inertia[1][0] = inertia[0][1];
    inertia[2][0] = inertia[0][2];
    inertia[2][1] = inertia[1][2];

    return inertia;
#else
    const float multipliers[2] = { 1.0f / 60.0f, 1.0f / 120.0f };
    float intg[10] = { 0, };
    float f1x, f1y, f1z, f2x, f2y, f2z, f3x, f3y, f3z;
    float g0x, g0y, g0z, g1x, g1y, g1z, g2x, g2y, g2z;

    for (int i = 0; i < numIndexes; i += 3) {
        const Vec3 &a = verts[indexes[i]].xyz;
        const Vec3 &b = verts[indexes[i + 1]].xyz;
        const Vec3 &c = verts[indexes[i + 2]].xyz;

        const Vec3 side0 = b - a;
        const Vec3 side1 = c - a;

        const Vec3 cr = side0.Cross(side1);

        Moment012SubExpressions(a.x, b.x, c.x, f1x, f2x, f3x, g0x, g1x, g2x);
        Moment012SubExpressions(a.y, b.y, c.y, f1y, f2y, f3y, g0y, g1y, g2y);
        Moment012SubExpressions(a.z, b.z, c.z, f1z, f2z, f3z, g0z, g1z, g2z);

        intg[4] += cr.x * f3x;
        intg[5] += cr.y * f3y;
        intg[6] += cr.z * f3z;
        intg[7] += cr.x * (a.y * g0x + b.y * g1x + c.y * g2x);
        intg[8] += cr.y * (a.z * g0y + b.z * g1y + c.z * g2y);
        intg[9] += cr.z * (a.x * g0z + b.x * g1z + c.x * g2z);
    }

    intg[4] *= multipliers[0];
    intg[5] *= multipliers[0];
    intg[6] *= multipliers[0];
    intg[7] *= multipliers[1];
    intg[8] *= multipliers[1];
    intg[9] *= multipliers[1];

    Mat3 inertia;
    inertia[0][0] = intg[5] + intg[6] - mass * (centroid.y * centroid.y + centroid.z * centroid.z);
    inertia[1][1] = intg[4] + intg[6] - mass * (centroid.z * centroid.z + centroid.x * centroid.x);
    inertia[2][2] = intg[4] + intg[5] - mass * (centroid.x * centroid.x + centroid.y * centroid.y);
    inertia[0][1] = -(intg[7] - mass * centroid.x * centroid.y);
    inertia[1][2] = -(intg[8] - mass * centroid.y * centroid.z);
    inertia[0][2] = -(intg[9] - mass * centroid.z * centroid.x);
    inertia[1][0] = inertia[0][1];
    inertia[2][0] = inertia[0][2];
    inertia[2][1] = inertia[1][2];

    return inertia;
#endif
}

// LOD 생성용 스킨 가중치 속성과 vertex lock (LOD 단순화 시 해당 vertex 가 다른 vertex 로 합쳐지는 것을 막는 제약) 을 만든다.
// verts 와 vertWeights 는 읽기만 하며, 결과는 skinAttributes 와 vertexLocks 에 저장한다.
// skinAttributes 는 vertex마다 8 개의 float 를 쓰며 attributeStride 는 float 단위다.
// vertexLocks 는 numVerts 크기이며 각 vertex의 meshoptimizer 잠금 플래그를 저장한다.
static void BuildSkinningLODAttributes(const VertexGenericLit *verts, uint32_t numVerts, const VertIndex *indexes, uint32_t numIndexes, const void *vertWeights, int maxWeights, float *skinAttributes, int attributeStride, byte *vertexLocks) {
    struct SkinningInfluences {
        uint32_t joints[8] = {};
        uint16_t weights[8] = {};
        int count = 0;

        void Add(uint32_t joint, uint16_t weight) {
            if (weight == 0) {
                return;
            }

            int slot = 0;
            while (slot < count && joints[slot] < joint) {
                slot++;
            }
            if (slot < count && joints[slot] == joint) {
                weights[slot] += weight;
                return;
            }
            for (int i = count; i > slot; i--) {
                joints[i] = joints[i - 1];
                weights[i] = weights[i - 1];
            }
            joints[slot] = joint;
            weights[slot] = weight;
            count++;
        }

        bool HasSameJoints(const SkinningInfluences &other) const {
            return count == other.count && memcmp(joints, other.joints, count * sizeof(joints[0])) == 0;
        }
    };

    assert(vertWeights && (maxWeights == 1 || maxWeights == 4 || maxWeights == 8));
    assert(attributeStride >= 8);

    std::unique_ptr<SkinningInfluences[]> influences(new SkinningInfluences[numVerts]);
    memset(vertexLocks, 0, numVerts);

    // 슬롯 순서와 0 가중치를 무시하고 실제 본 ID 순으로 정렬한다. 중복 본의 가중치는 합친다.
    for (uint32_t i = 0; i < numVerts; i++) {
        SkinningInfluences &skin = influences[i];
        if (maxWeights == 1) {
            skin.Add(static_cast<const VertexWeight1 *>(vertWeights)[i].jointIndex, 255);
        } else if (maxWeights == 4) {
            const VertexWeight4 &weights = static_cast<const VertexWeight4 *>(vertWeights)[i];
            for (int j = 0; j < 4; j++) {
                skin.Add(weights.jointIndexes[j], weights.jointWeights[j]);
            }
        } else {
            const VertexWeight8 &weights = static_cast<const VertexWeight8 *>(vertWeights)[i];
            for (int j = 0; j < 8; j++) {
                skin.Add(weights.jointIndexes[j], weights.jointWeights[j]);
            }
        }

        float *attributes = skinAttributes + size_t(i) * attributeStride;
        for (int j = 0; j < 8; j++) {
            attributes[j] = skin.weights[j] / 255.0f;
        }
    }

    // 서로 다른 본 구성의 경계를 고정하므로, 단순화 가능한 영역에서는 같은 속성 슬롯이 같은 본을 뜻한다.
    // 본 ID 자체는 수치 속성으로 비교하지 않는다. 전체 스켈레톤의 본 수와 무관하게 8개 속성만 사용한다.
    for (uint32_t i = 0; i < numIndexes; i += 3) {
        for (int edge = 0; edge < 3; edge++) {
            const VertIndex a = indexes[i + edge];
            const VertIndex b = indexes[i + (edge + 1) % 3];

            if (!influences[a].HasSameJoints(influences[b])) {
                vertexLocks[a] = vertexLocks[b] = meshopt_SimplifyVertex_Lock;
            }
        }
    }

    // 같은 위치의 UV/노멀 분리 vertex도 스킨 변형이 다르면 고정한다. 위치 용접으로 경계를 넘지 않게 한다.
    std::unique_ptr<unsigned int[]> positionRemap(new unsigned int[numVerts]);
    meshopt_generatePositionRemap(positionRemap.get(), &verts[0].xyz.x, numVerts, sizeof(verts[0]));

    for (uint32_t i = 0; i < numVerts; i++) {
        const unsigned int source = positionRemap[i];
        const SkinningInfluences &a = influences[i];
        const SkinningInfluences &b = influences[source];

        if (!a.HasSameJoints(b) || memcmp(a.weights, b.weights, a.count * sizeof(a.weights[0])) != 0) {
            vertexLocks[i] = vertexLocks[source] = meshopt_SimplifyVertex_Lock;
        }
    }
}

void SubMesh::GenerateLODs(int maxLevels) {
    if (!alloced || type != Mesh::Type::Reference || vertexCache->buffer != Graphics::NullBuffer ||
        indexCache->buffer != Graphics::NullBuffer || lodIndexCaches || (numJointWeights > 0 && !vertWeights) || maxLevels < 0) {
        BE_WARNLOG("SubMesh::GenerateLODs: requires a reference mesh with GPU skin weights for skinned data before GPU upload and a nonnegative limit\n");
        return;
    }

    lods.Clear();

    if (numVerts == 0 || numIndexes < 6 || numIndexes % 3 != 0) {
        return;
    }

    // 공유 vertex는 변경하지 않는다. UV, 노멀, vertex 색상도 단순화 비용에 반영한다.
    const int attributeCount = vertWeights ? 17 : 9;
    std::unique_ptr<float[]> attributes(new float[size_t(numVerts) * attributeCount]);
    std::unique_ptr<byte[]> vertexLocks;

    for (int i = 0; i < numVerts; i++) {
        const Vec3 normal = verts[i].GetNormal();
        const Vec2 texCoord = verts[i].GetTexCoord();
        const Color4 color = verts[i].GetFloatColor();
        const float geometry[] = {normal.x, normal.y, normal.z, texCoord.x, texCoord.y, color.r, color.g, color.b, color.a};
        memcpy(attributes.get() + size_t(i) * attributeCount, geometry, sizeof(geometry));
    }

    if (vertWeights) {
        vertexLocks.reset(new byte[numVerts]);
        BuildSkinningLODAttributes(verts, numVerts, indexes, numIndexes, vertWeights, MaxVertexWeights(), attributes.get() + 9, attributeCount, vertexLocks.get());
    }

    // 스킨 가중치도 단순화 비용에 반영한다. 오차는 바인드 포즈 기준이며 애니메이션의 최대 변형 오차는 아니다.
    const float attributeWeights[] = {0.5f, 0.5f, 0.5f, 0.1f, 0.1f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    const float *positions = &verts[0].xyz.x;
    const float errorScale = meshopt_simplifyScale(positions, numVerts, sizeof(verts[0]));
    std::unique_ptr<VertIndex[]> simplifiedIndexes(new VertIndex[numIndexes]);
    int previousCount = numIndexes;

    // 원본에서 50%, 25%, ...를 목표로 각각 생성하며 오차/토폴로지 제약을 우선한다.
    // 머티리얼별로 분리된 표면 사이에 틈이 생기지 않도록 경계 vertex를 고정한다.
    for (int targetTriangles = numIndexes / 6; targetTriangles > 0; targetTriangles /= 2) {
        if (maxLevels > 0 && lods.Count() >= maxLevels) {
            break;
        }

        float error = 0.0f;
        const size_t count = meshopt_simplifyWithAttributes(simplifiedIndexes.get(), indexes, numIndexes, positions, numVerts, sizeof(verts[0]), attributes.get(), attributeCount * sizeof(float),
            attributeWeights, attributeCount, vertexLocks.get(), targetTriangles * 3, 0.01f, meshopt_SimplifyLockBorder, &error);
        if (count == 0 || count >= size_t(previousCount)) {
            break;
        }

        LOD &lod = lods.Alloc();
        lod.indexes.SetCount(static_cast<int>(count));
        lod.error = Max(error * errorScale, lods.Count() > 1 ? lods[lods.Count() - 2].error : 0.0f);
        meshopt_optimizeVertexCache(lod.indexes.Ptr(), simplifiedIndexes.get(), count, numVerts);
        previousCount = static_cast<int>(count);
    }
}

void SubMesh::OptimizeIndexedTriangles() {
    if (OptimizeVertexCache()) {
        OptimizeVertexFetch(0);
    }
}

bool SubMesh::OptimizeVertexCache() {
    if (!alloced || numVerts == 0 || numIndexes == 0) {
        return false;
    }

    if (type != Mesh::Type::Reference || vertexCache->buffer != Graphics::NullBuffer || indexCache->buffer != Graphics::NullBuffer || lodIndexCaches) {
        BE_WARNLOG("SubMesh::OptimizeVertexCache: requires a reference mesh before GPU upload\n");
        return false;
    }

    assert(numIndexes % 3 == 0);
    meshopt_optimizeVertexCache(indexes, indexes, numIndexes, numVerts);

    // 정점 순서가 그대로여도 삼각형 순서가 바뀌면 각 모서리에 저장된 인접 삼각형 인덱스가 무효화된다.
    // ComputeEdges 플래그가 설정되어 있으면 FinishSurfaces 에서 모서리 정보를 다시 계산한다.
    if (edgesCalculated) {
        Mem_AlignedFree(edges);
        Mem_AlignedFree(edgeIndexes);
        edges = nullptr;
        edgeIndexes = nullptr;
        numEdges = 0;
        edgesCalculated = false;
    }
    return true;
}

void SubMesh::OptimizeVertexFetch(int firstLOD) {
    unsigned int *remap = (unsigned int *)Mem_Alloc16(sizeof(*remap) * numVerts);
    unsigned int nextVertex = static_cast<unsigned int>(meshopt_optimizeVertexFetchRemap(remap, Indexes(firstLOD), NumIndexes(firstLOD), numVerts));

    // 더 정밀한 LOD 에서 처음 참조하는 정점만 뒤에 붙여 각 LOD 의 삼각형 순서를 유지한다.
    for (int level = firstLOD - 1; level >= 0 && nextVertex < numVerts; --level) {
        const VertIndex *levelIndexes = Indexes(level);
        const int count = NumIndexes(level);
        for (int i = 0; i < count; ++i) {
            unsigned int &index = remap[levelIndexes[i]];
            if (index == ~0u) {
                index = nextVertex++;
            }
        }
    }

    bool remapNeeded = false;
    for (int i = 0; i < numVerts; i++) {
        // Preserve unreferenced vertices so bounds and auxiliary vertex data remain valid.
        if (remap[i] == ~0u) {
            remap[i] = nextVertex++;
        }
        remapNeeded |= remap[i] != static_cast<unsigned int>(i);
    }
    assert(nextVertex == numVerts);

    if (numMirroredVerts > 0 && remapNeeded) {
        // Mirrored vertices must remain a suffix for NumOriginalVerts and FixMirroredVerts.
        unsigned int *vertexOrder = (unsigned int *)Mem_Alloc16(sizeof(*vertexOrder) * numVerts);
        for (int i = 0; i < numVerts; i++) {
            vertexOrder[remap[i]] = i;
        }

        const unsigned int numOriginalVerts = NumOriginalVerts();
        unsigned int nextOriginal = 0;
        unsigned int nextMirrored = numOriginalVerts;
        remapNeeded = false;
        for (int i = 0; i < numVerts; i++) {
            const unsigned int oldIndex = vertexOrder[i];
            const unsigned int newIndex = oldIndex < numOriginalVerts ? nextOriginal++ : nextMirrored++;
            remap[oldIndex] = newIndex;
            remapNeeded |= oldIndex != newIndex;
        }
        Mem_AlignedFree(vertexOrder);
    }

    if (remapNeeded) {
        VertexGenericLit *newVerts = (VertexGenericLit *)Mem_Alloc16(sizeof(*newVerts) * numVerts);
        meshopt_remapVertexBuffer(newVerts, verts, numVerts, sizeof(*verts), remap);
        Mem_AlignedFree(verts);
        verts = newVerts;

        if (vertWeights) {
            const int weightSize = VertexWeightSize();
            void *newVertWeights = Mem_Alloc16(static_cast<size_t>(weightSize) * numVerts);
            meshopt_remapVertexBuffer(newVertWeights, vertWeights, numVerts, weightSize, remap);
            Mem_AlignedFree(vertWeights);
            vertWeights = newVertWeights;
        }

        if (numJointWeights > 0) {
            // CPU weights are variable-length groups terminated by nextVertOffset != 0.
            // Build destination offsets once, then copy each group with its weighted positions.
            assert(jointWeights && jointWeightVerts);
            int *weightOffsets = (int *)Mem_Alloc16(sizeof(*weightOffsets) * (static_cast<size_t>(numVerts) + 1));
            int sourceOffset = 0;
            for (int i = 0; i < numVerts; i++) {
                const int firstWeight = sourceOffset;
                do {
                    assert(sourceOffset < numJointWeights);
                } while (jointWeights[sourceOffset++].nextVertOffset == 0);
                weightOffsets[remap[i] + 1] = sourceOffset - firstWeight;
            }
            assert(sourceOffset == numJointWeights);

            weightOffsets[0] = 0;
            for (int i = 0; i < numVerts; i++) {
                weightOffsets[i + 1] += weightOffsets[i];
            }

            JointWeight *newJointWeights = (JointWeight *)Mem_Alloc16(sizeof(*newJointWeights) * numJointWeights);
            Vec4 *newJointWeightVerts = (Vec4 *)Mem_Alloc16(sizeof(*newJointWeightVerts) * numJointWeights);
            sourceOffset = 0;
            for (int i = 0; i < numVerts; i++) {
                const unsigned int newIndex = remap[i];
                const int destinationOffset = weightOffsets[newIndex];
                const int weightCount = weightOffsets[newIndex + 1] - destinationOffset;
                memcpy(newJointWeights + destinationOffset, jointWeights + sourceOffset, sizeof(*jointWeights) * weightCount);
                memcpy(newJointWeightVerts + destinationOffset, jointWeightVerts + sourceOffset, sizeof(*jointWeightVerts) * weightCount);
                sourceOffset += weightCount;
            }
            Mem_AlignedFree(weightOffsets);
            Mem_AlignedFree(jointWeights);
            Mem_AlignedFree(jointWeightVerts);
            jointWeights = newJointWeights;
            jointWeightVerts = newJointWeightVerts;
        }

        if (numMirroredVerts > 0) {
            const int numOriginalVerts = NumOriginalVerts();
            VertIndex *newMirroredVerts = (VertIndex *)Mem_Alloc16(sizeof(*newMirroredVerts) * numMirroredVerts);
            for (int i = 0; i < numMirroredVerts; i++) {
                newMirroredVerts[remap[numOriginalVerts + i] - numOriginalVerts] = remap[mirroredVerts[i]];
            }
            Mem_AlignedFree(mirroredVerts);
            mirroredVerts = newMirroredVerts;
        }

        if (dominantTris) {
            // Geometry is unchanged; keep the selected triangles and normalization scales.
            DominantTri *newDominantTris = (DominantTri *)Mem_Alloc16(sizeof(*newDominantTris) * numVerts);
            for (int i = 0; i < numVerts; i++) {
                DominantTri &tri = newDominantTris[remap[i]];
                tri = dominantTris[i];
                tri.v2 = remap[tri.v2];
                tri.v3 = remap[tri.v3];
            }
            Mem_AlignedFree(dominantTris);
            dominantTris = newDominantTris;
        }

        meshopt_remapIndexBuffer(indexes, indexes, numIndexes, remap);
        for (LOD &lod : lods) {
            meshopt_remapIndexBuffer(lod.indexes.Ptr(), lod.indexes.Ptr(), lod.indexes.Count(), remap);
        }
    }
    Mem_AlignedFree(remap);
}

BE_NAMESPACE_END
