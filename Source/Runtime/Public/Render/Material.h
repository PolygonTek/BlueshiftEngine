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

/*
-------------------------------------------------------------------------------

    Material

-------------------------------------------------------------------------------
*/

#include "Containers/HashMap.h"
#include "Shader.h"

class MaterialEditor;

BE_NAMESPACE_BEGIN

class Dict;
class Texture;
class Shader;

class Material {
    friend class MaterialManager;
    friend class ::MaterialEditor;
    friend class Batch;

public:
    // Material sampling policy; Default inherits the renderer's global settings.
    enum class TextureFilter : uint8_t {
        Default,
        Nearest,
        Bilinear,
        Trilinear,
        Anisotropic,
        Count
    };

    static constexpr int Version = 2;

    struct Flag {
        enum Enum {
            PolygonOffset       = BIT(0),
            NoShadow            = BIT(1),
            ForceShadow         = BIT(2),
            UnsmoothTangents    = BIT(4),
            LoadedFromFile      = BIT(9)
        };
    };

    struct Type {
        enum Enum {
            Surface             = 0,
            Decal               = 1,
            Light               = 2,
            BlendLight          = 3,
            FogLight            = 4
        };
    };

    struct Sort {
        enum Enum {
            Bad                 = 0,
            SubView             = 1,
            Opaque              = 2,
            AlphaTest           = 3,
            Sky                 = 4,
            Translucent         = 10,
            Overlay             = 11,
            Nearest             = 15
        };
    };

    struct VertexColorMode {
        enum Enum {
            Ignore,
            Modulate,
            InverseModulate
        };
    };

    // Hints for material by one texture
    struct TextureHint {
        enum Enum {
            None,
            Light,
            VertexColor,
            Lightmapped,
            Sprite,
            Overlay,
            EnvCubeMap
        };
    };

    struct RenderingMode {
        enum Enum {
            Opaque,
            AlphaCutoff,
            AlphaBlend
        };
    };

    // Controls how transparent objects are rendered.
    // This is only valid when the rendering mode is alpha blend.
    struct Transparency {
        enum Enum {
            Default,            ///< Render normally.
            TwoPassesOneSide,   ///< Render in the depth buffer, then again in color buffer.
            TwoPassesTwoSides   ///< Render twice in the color buffer first with its back faces, then with its front faces.
        };
    };

    struct ShaderPass {
        RenderingMode::Enum     renderingMode;
        Transparency::Enum      transparency;
        int                     cullType;
        int                     stateBits;
        int                     depthTestBits;
        float                   cutoffAlpha;
        VertexColorMode::Enum   vertexColorMode;
        bool                    useOwnerColor;
        Color4                  constantColor;
        Texture *               texture;
        Graphics::AddressMode::Enum textureAddressMode = Graphics::AddressMode::Repeat;
        TextureFilter           textureFilter = TextureFilter::Default;
        Vec2                    tcScale;
        Vec2                    tcTranslation;
        Point                   imageBorderLT = Point(0, 0);
        Point                   imageBorderRB = Point(0, 0);
        bool                    instancingEnabled;
        Shader *                referenceShader;
        Shader *                shader;
        StrHashMap<Shader::Property> shaderProperties;
    };

    Material();
    ~Material();

    const char *                GetName() const { return name; }
    const char *                GetHashName() const { return hashName; }
    int                         GetFlags() const { return flags; }
    Type::Enum                  GetType() const { return type; }
    RenderingMode::Enum         GetRenderingMode() const { return pass->renderingMode; }
    void                        SetRenderingMode(RenderingMode::Enum mode);
    Graphics::AddressMode::Enum GetTextureAddressMode() const { return pass->textureAddressMode; }
    void                        SetTextureAddressMode(Graphics::AddressMode::Enum mode) { pass->textureAddressMode = mode; }
    TextureFilter               GetTextureFilter() const { return pass->textureFilter; }
    void                        SetTextureFilter(TextureFilter filter) { pass->textureFilter = filter; }
    int                         GetCullType() const { return pass->cullType; }
    Sort::Enum                  GetSort() const { return sort; }

    const Point &               GetImageBorderLT() const { return pass->imageBorderLT; }
    const Point &               GetImageBorderRB() const { return pass->imageBorderRB; }

    bool                        IsLitSurface() const;
    bool                        IsSkySurface() const;
    bool                        IsShadowCaster() const;

    const ShaderPass *          GetPass() const { return pass; }
    ShaderPass *                GetPass() { return pass; }

    void                        SetName(const char *name) { this->name = name; }

    bool                        Create(const char *text);

    void                        Purge();

    bool                        Load(const char *filename);
    bool                        Reload();

    void                        Write(const char *filename);

    Material *                  AddRefCount() { refCount++; return this; }
    const Material *            AddRefCount() const { refCount++; return this; }
    int                         GetRefCount() const { return refCount; }

    void                        ChangeShader(Shader *shader);
    void                        CommitShaderPropertiesChanged();

private:
    void                        Finish();
    bool                        ParsePass(Lexer &lexer, ShaderPass *pass);
    bool                        ParseRenderingMode(Lexer &lexer, RenderingMode::Enum *renderingMode) const;
    bool                        ParseDepthTest(Lexer &lexer, int *depthTest) const;
    bool                        ParseBlendFunc(Lexer &lexer, int *blendSrc, int *blendDst) const;
    //void                      MultiplyTextureMatrix(Pass *pass, int inMatrix[2][3]);
    bool                        ParseShaderProperties(Lexer &lexer, Dict &properties) const;
    bool                        ParseShader(Lexer &lexer, Shader *&referenceShader, StrHashMap<Shader::Property> &shaderProperties) const;

    Str                         hashName;
    Str                         name;
    mutable int                 refCount = 0;           // reference count
    bool                        permanence = false;     // is permanent material ?
    int                         index = -1;             // index for sorting materials when rendering

    int                         version;
    int                         flags = 0;
    Type::Enum                  type = Type::Surface;
    Sort::Enum                  sort = Sort::Bad;

    ShaderPass *                pass = nullptr;
};

BE_INLINE Material::Material() {
}

BE_INLINE Material::~Material() {
    Purge();
}

class MaterialManager {
    friend class Material;

public:
    void                        Init();
    void                        Shutdown();

    Material *                  AllocMaterial(const char *name);
    Material *                  FindMaterial(const char *name) const;
    Material *                  GetMaterial(const char *name);
    Material *                  GetSingleTextureMaterial(const Texture *texture, Material::TextureHint::Enum hint = Material::TextureHint::None);

    Graphics::Handle            GetMaterialSampler(Graphics::AddressMode::Enum addressMode, Material::TextureFilter filter, const Texture *texture) const;
                                // Refresh after global texture filtering changes.
    void                        UpdateSamplers();

    void                        ReleaseMaterial(Material *material, bool immediateDestroy = false);
    void                        DestroyMaterial(Material *material);
    void                        DestroyUnusedMaterials();

    void                        PrecacheMaterial(const char *filename);

    void                        RenameMaterial(Material *material, const Str &newName);

    int                         GetIndexByMaterial(const Material *material) const { return material->index; }

                                // pre-defined materials
    static Material *           defaultMaterial;
    static Material *           whiteMaterial;
    static Material *           unlitMaterial;
    static Material *           blendMaterial;
    static Material *           whiteLightMaterial;
    static Material *           zeroClampLightMaterial;
    static Material *           defaultSkyboxMaterial;

    static const int            MaxCount = 65536;

private:
    static void                 Cmd_ListMaterials(const CmdArgs &args);
    static void                 Cmd_ReloadMaterial(const CmdArgs &args);

    void                        CreateEngineMaterials();

    enum MaterialSamplerMode {
        DefaultMipmapped,
        DefaultBase,
        NearestBase,
        NearestMipmapped,
        BilinearMipmapped,
        LinearBase,
        TrilinearMipmapped,
        AnisotropicMipmapped,
        MaterialSamplerCount
    };

    StrIHashMap<Material *>     materialHashMap;
    Graphics::Handle            materialSamplers[4][MaterialSamplerCount] = {}; // address mode, sampling mode
};

extern MaterialManager          materialManager;

BE_NAMESPACE_END
