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

#pragma once

#include "Containers/Array.h"
#include "Containers/HashMap.h"
#include "Core/Delegate.h"
#include "Material.h"

/*
---------------------------------------------------------------------------------------------------

    Material Manager

    파이프라인 설정이 같은 머티리얼은 MaterialPipelineKey 를 공유한다.

---------------------------------------------------------------------------------------------------
*/

class MaterialManager {
    friend class Material;

public:
    void                            Init();
    void                            Shutdown();

    void                            UpdateFrame();

    SharedPtr<Material>             AllocMaterial(const char *hashName);
    SharedPtr<Material>             FindMaterial(const char *hashName) const;
    SharedPtr<Material>             GetMaterial(const char *hashName);
    SharedPtr<Material>             GetSingleTextureMaterial(const char *textureFilename, Material::TextureHint hint = Material::TextureHint::None);

    uint32_t                        GetStreamingMaterialCount() const { return streamingMaterials.Count(); }
    void                            ApplyStreamingFeedback(const uint32_t *feedbackData, uint32_t feedbackCapacity);

    SharedPtr<Material>             defaultUnlitMaterial;
    SharedPtr<Material>             defaultLitMaterial;
    SharedPtr<Material>             whiteUnlitMaterial;
    SharedPtr<Material>             whiteLitMaterial;
    SharedPtr<Material>             blendUnlitMaterial;
    SharedPtr<Material>             blendLitMaterial;
    SharedPtr<Material>             defaultSkyboxMaterial;

private:
    struct MaterialPipelineKey {
        const ShaderTemplate *      shaderTemplate;
        BE1::Array<int>             shaderDefineValues;
        Material::RenderingMode     renderingMode;
        RHI::CullMode               cullMode;
        RHI::BlendStateType         blendType;

        int                         hashKey;
        int                         refCount;
    };

    void                            UpdatePipelineKey(Material *material);
    void                            ReleasePipelineKey(Material *material);
    void                            OnShaderTemplateReloaded(const ShaderTemplate *shaderTemplate, const BE1::Array<ShaderPropertyDesc> &oldProperties);
    void                            CleanExpiredMaterials();
    void                            CreateDefaultMaterials();
    void                            DestroyDefaultMaterials();
    void                            RefreshStreamingMaterial(Material *material);
    void                            RegisterStreamingMaterial(Material *material);
    void                            UnregisterStreamingMaterial(Material *material);

    BE1::StrIHashMap<WeakPtr<Material>> materialHashMap;
    int                             expiredMaterialHashMapCursor = 0;
    uint32_t                        nextMaterialIndex = 0;
    BE1::Array<WeakPtr<Material>>   streamingMaterials;

    BE1::Array<MaterialPipelineKey> pipelineKeys;
    BE1::HashIndex                  pipelineKeyHash;
    BE1::Array<int>                 freePipelineKeyIndices;
    BE1::Array<int>                 pendingDefines;

    BE1::DelegateHandle             shaderTemplateReloadedHandle;
};

extern MaterialManager              materialManager;
