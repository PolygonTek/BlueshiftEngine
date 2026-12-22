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
#include "Render/Frontend/RenderWorld.h"
#include "Platform/PlatformSystem.h"
#include "Render/RenderSystem.h"
#include "Render/RenderCvars.h"
#include "Render/RenderContext.h"
#include "Render/RenderInternal.h"
#include "Render/Backend/RenderBackend.h"
#include "Render/Frontend/RenderCamera.h"
#include "Render/Texture/Texture.h"
#include "Physics/Physics.h"
#include "Scene/Scene.h"
#include "Scene/SceneRegistry.h"
#include "App.h"

#ifdef ENABLE_IMGUI
#include "imgui/imgui.h"
#include "Shaders/SSR/SSRInterop.h"
#include "Shaders/ToneMapping/ToneMappingInterop.h"
#endif

extern BE1::TCVar<bool>         app_showFps;
extern BE1::TCVar<bool>         app_showStats;
extern BE1::TRangedCVar<int>    app_convolutionBloomKernelSource;
extern BE1::TRangedCVar<int>    app_convolutionBloomKernelPreset;
extern BE1::TRangedCVar<int>    app_convolutionBloomAperturePreset;

#ifdef ENABLE_IMGUI
static const ImVec4    ImGuiWarningTextColor(1.0f, 1.0f, 0.0f, 1.0f);

void App::UpdateImGuiStatsPlotHistory() {
    const float stats[ImGuiStatsPlotSeriesCount] = {
        statFrameAverageMsec,
        statGameAverageMsec,
        statRenderFrontendAverageMsec,
        renderSystem && renderSystem->GetBackend() ? renderSystem->GetBackend()->GetStatRenderAverageMsec() : 0.0f,
        mainRenderContext ? mainRenderContext->GetStatGpuAverageMsec() : 0.0f
    };

    for (int seriesIndex = 0; seriesIndex < ImGuiStatsPlotSeriesCount; ++seriesIndex) {
        imguiStatsPlotSamples[seriesIndex][imguiStatsPlotWriteIndex] = stats[seriesIndex];
    }

    imguiStatsPlotWriteIndex = (imguiStatsPlotWriteIndex + 1) % ImGuiStatsPlotHistoryLength;
    imguiStatsPlotSampleCount = BE1::Min(imguiStatsPlotSampleCount + 1, ImGuiStatsPlotHistoryLength);
}

void App::BuildImGuiStatsPlotWindow() {
    if (!imguiShowStatsPlotWindow) {
        return;
    }

    static const char *statNames[ImGuiStatsPlotSeriesCount] = {
        "Frame",
        "Game",
        "Frontend",
        "Backend",
        "GPU"
    };
    static const ImVec4 statColors[ImGuiStatsPlotSeriesCount] = {
        ImVec4(0.65f, 0.65f, 0.65f, 1.00f), // Frame
        ImVec4(0.95f, 0.85f, 0.25f, 1.00f), // Game
        ImVec4(0.25f, 0.55f, 1.00f, 1.00f), // Frontend
        ImVec4(0.90f, 0.35f, 0.25f, 1.00f), // Backend
        ImVec4(0.30f, 0.75f, 0.35f, 1.00f)  // GPU
    };

    const float fontSize = ImGui::GetFontSize();
    ImGui::SetNextWindowSize(ImVec2(fontSize * 42.0f, fontSize * 24.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Frame Timing", &imguiShowStatsPlotWindow)) {
        ImGui::End();
        return;
    }

    const int latestSampleIndex = (imguiStatsPlotWriteIndex + ImGuiStatsPlotHistoryLength - 1) % ImGuiStatsPlotHistoryLength;
    float maxMsec = 1.0f;
    for (int seriesIndex = 0; seriesIndex < ImGuiStatsPlotSeriesCount; ++seriesIndex) {
        for (int sampleOffset = 0; sampleOffset < imguiStatsPlotSampleCount; ++sampleOffset) {
            const int sampleIndex = (imguiStatsPlotSampleCount == ImGuiStatsPlotHistoryLength)
                ? (imguiStatsPlotWriteIndex + sampleOffset) % ImGuiStatsPlotHistoryLength
                : sampleOffset;
            maxMsec = BE1::Max(maxMsec, imguiStatsPlotSamples[seriesIndex][sampleIndex]);
        }
    }
    maxMsec *= 1.15f;

    const float contentWidth = ImGui::GetContentRegionAvail().x;
    const float timingInfoWidth = fontSize * 11.0f;
    const float plotSpacing = ImGui::GetStyle().ItemSpacing.x;
    const bool showTimingInfoRight = contentWidth >= fontSize * 16.0f;
    const float plotWidth = showTimingInfoRight ? BE1::Max(contentWidth - timingInfoWidth - plotSpacing, fontSize * 6.0f) : contentWidth;
    const ImVec2 plotSize(plotWidth, fontSize * 12.0f);
    ImGui::InvisibleButton("##StatsPlotCanvas", plotSize);

    const ImVec2 plotMin = ImGui::GetItemRectMin();
    const ImVec2 plotMax = ImGui::GetItemRectMax();
    ImDrawList *drawList = ImGui::GetWindowDrawList();

    drawList->AddRectFilled(plotMin, plotMax, IM_COL32(16, 18, 22, 220));
    drawList->AddRect(plotMin, plotMax, IM_COL32(96, 104, 116, 255));

    for (int gridIndex = 1; gridIndex < 4; ++gridIndex) {
        const float y = plotMin.y + (plotMax.y - plotMin.y) * gridIndex / 4.0f;
        drawList->AddLine(ImVec2(plotMin.x, y), ImVec2(plotMax.x, y), IM_COL32(96, 104, 116, 80));
    }

    if (imguiStatsPlotSampleCount > 1) {
        const float plotWidth = plotMax.x - plotMin.x;
        const float plotHeight = plotMax.y - plotMin.y;
        const float invMaxMsec = 1.0f / maxMsec;

        for (int seriesIndex = 0; seriesIndex < ImGuiStatsPlotSeriesCount; ++seriesIndex) {
            const ImU32 color = ImGui::ColorConvertFloat4ToU32(statColors[seriesIndex]);

            for (int sampleOffset = 1; sampleOffset < imguiStatsPlotSampleCount; ++sampleOffset) {
                const int prevSampleIndex = (imguiStatsPlotSampleCount == ImGuiStatsPlotHistoryLength)
                    ? (imguiStatsPlotWriteIndex + sampleOffset - 1) % ImGuiStatsPlotHistoryLength
                    : sampleOffset - 1;
                const int sampleIndex = (imguiStatsPlotSampleCount == ImGuiStatsPlotHistoryLength)
                    ? (imguiStatsPlotWriteIndex + sampleOffset) % ImGuiStatsPlotHistoryLength
                    : sampleOffset;

                const float x0 = plotMin.x + plotWidth * (sampleOffset - 1) / (imguiStatsPlotSampleCount - 1);
                const float x1 = plotMin.x + plotWidth * sampleOffset / (imguiStatsPlotSampleCount - 1);
                const float y0 = plotMax.y - BE1::Min(imguiStatsPlotSamples[seriesIndex][prevSampleIndex] * invMaxMsec, 1.0f) * plotHeight;
                const float y1 = plotMax.y - BE1::Min(imguiStatsPlotSamples[seriesIndex][sampleIndex] * invMaxMsec, 1.0f) * plotHeight;

                drawList->AddLine(ImVec2(x0, y0), ImVec2(x1, y1), color, 1.5f);
            }
        }
    }

    if (showTimingInfoRight) {
        ImGui::SameLine();
    }
    ImGui::BeginGroup();
    ImGui::Text("Scale");
    ImGui::Text("0.00 - %.2f ms", maxMsec);
    ImGui::Spacing();
    for (int seriesIndex = 0; seriesIndex < ImGuiStatsPlotSeriesCount; ++seriesIndex) {
        ImGui::ColorButton(statNames[seriesIndex], statColors[seriesIndex], ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, ImVec2(fontSize, fontSize));
        ImGui::SameLine();
        ImGui::Text("%s %.2f ms", statNames[seriesIndex], imguiStatsPlotSamples[seriesIndex][latestSampleIndex]);
    }
    ImGui::EndGroup();

    if (mainRenderContext) {
        ImGui::Separator();
        ImGui::Text("GPU Timing Breakdown");

        struct GpuTimingTagRow {
            int                 tagIndex;
            GpuTiming::Tag      tag;
            float               msec;
        };

        GpuTimingTagRow rows[static_cast<int>(GpuTiming::Tag::Count)];
        int rowCount = 0;
        for (int tagIndex = 0; tagIndex < static_cast<int>(GpuTiming::Tag::Count); ++tagIndex) {
            const GpuTiming::Tag tag = static_cast<GpuTiming::Tag>(tagIndex);
            if (!mainRenderContext->IsGpuTagMeasured(tag)) {
                continue;
            }
            const float tagMsec = mainRenderContext->GetStatGpuTagAverageMsec(tag);

            GpuTimingTagRow &row = rows[rowCount++];
            row.tagIndex = tagIndex;
            row.tag = tag;
            row.msec = tagMsec;
        }

        if (rowCount > 0) {
            const ImGuiTableFlags tableFlags =
                ImGuiTableFlags_Sortable |
                ImGuiTableFlags_SortTristate |
                ImGuiTableFlags_RowBg |
                ImGuiTableFlags_BordersInnerV |
                ImGuiTableFlags_Resizable |
                ImGuiTableFlags_SizingStretchProp;

            if (ImGui::BeginTable("GpuTimingBreakdownTable", 3, tableFlags)) {
                ImGui::TableSetupColumn("Index", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_PreferSortAscending, fontSize * 4.0f);
                ImGui::TableSetupColumn("Tag", ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_PreferSortAscending);
                ImGui::TableSetupColumn("Avg ms", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_PreferSortDescending, fontSize * 7.0f);
                ImGui::TableHeadersRow();

                ImGuiTableSortSpecs *sortSpecs = ImGui::TableGetSortSpecs();
                if (sortSpecs && sortSpecs->SpecsCount > 0) {
                    const ImGuiTableColumnSortSpecs &sortSpec = sortSpecs->Specs[0];

                    auto compareRows = [](const GpuTimingTagRow &lhs, const GpuTimingTagRow &rhs, const ImGuiTableColumnSortSpecs &sortSpec) {
                        int result = 0;
                        switch (sortSpec.ColumnIndex) {
                        case 0:
                            result = lhs.tagIndex - rhs.tagIndex;
                            break;
                        case 1:
                            result = strcmp(GpuTiming::TagName(lhs.tag), GpuTiming::TagName(rhs.tag));
                            break;
                        case 2:
                            result = lhs.msec < rhs.msec ? -1 : (lhs.msec > rhs.msec ? 1 : 0);
                            break;
                        default:
                            break;
                        }
                        if (result == 0) {
                            result = lhs.tagIndex - rhs.tagIndex;
                        }
                        return sortSpec.SortDirection == ImGuiSortDirection_Descending ? result > 0 : result < 0;
                    };

                    for (int rowIndex = 1; rowIndex < rowCount; ++rowIndex) {
                        const GpuTimingTagRow row = rows[rowIndex];
                        int insertIndex = rowIndex;
                        while (insertIndex > 0 && compareRows(row, rows[insertIndex - 1], sortSpec)) {
                            rows[insertIndex] = rows[insertIndex - 1];
                            --insertIndex;
                        }
                        rows[insertIndex] = row;
                    }

                    sortSpecs->SpecsDirty = false;
                }

                for (int rowIndex = 0; rowIndex < rowCount; ++rowIndex) {
                    const GpuTimingTagRow &row = rows[rowIndex];
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::Text("%d", row.tagIndex);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(GpuTiming::TagName(row.tag));
                    ImGui::TableSetColumnIndex(2);
                    ImGui::Text("%.3f", row.msec);
                }

                ImGui::EndTable();
            }
        } else {
            ImGui::Text("No GPU tag samples yet");
        }
    }

    ImGui::End();
}

struct ImGuiTextureViewerEntry {
    char                    label[64] = {};
    const RHI::Texture *    texture = nullptr;
    uint32_t                viewCount = 0;
};

static void AddImGuiTextureViewerEntry(ImGuiTextureViewerEntry *entries, int maxEntries, int &entryCount, const char *label, const RHI::Texture *texture, uint32_t hiddenTailViews = 0) {
    if (entryCount >= maxEntries || !texture || texture->GetViewCount(RHI::ViewType::SRV) <= hiddenTailViews) {
        return;
    }

    ImGuiTextureViewerEntry &entry = entries[entryCount++];
    BE1::Str::Copynz(entry.label, label, sizeof(entry.label));
    entry.texture = texture;
    entry.viewCount = texture->GetViewCount(RHI::ViewType::SRV) - hiddenTailViews;
}

static void AppendImGuiTextureFlagName(char *text, size_t textSize, bool &hasText, RHI::TextureFlag flag) {
    if (!text || textSize == 0) {
        return;
    }

    const char *flagName = RHI::Renderer::TextureFlagName(flag);
    const char *separator = hasText ? " | " : "";
    const size_t textLength = strlen(text);
    if (textLength >= textSize - 1) {
        return;
    }

    BE1::Str::snPrintf(text + textLength, static_cast<int>(textSize - textLength), "%s%s", separator, flagName);
    hasText = true;
}

static void TextureFlagsToText(RHI::TextureFlag flags, char *text, size_t textSize) {
    if (!text || textSize == 0) {
        return;
    }

    text[0] = '\0';
    if (flags == RHI::TextureFlag::None) {
        BE1::Str::Copynz(text, RHI::Renderer::TextureFlagName(RHI::TextureFlag::None), static_cast<int>(textSize));
        return;
    }

    bool hasText = false;
    if (BE1::HasFlag(flags, RHI::TextureFlag::RenderTarget)) {
        AppendImGuiTextureFlagName(text, textSize, hasText, RHI::TextureFlag::RenderTarget);
    }
    if (BE1::HasFlag(flags, RHI::TextureFlag::DepthStencil)) {
        AppendImGuiTextureFlagName(text, textSize, hasText, RHI::TextureFlag::DepthStencil);
    }
    if (BE1::HasFlag(flags, RHI::TextureFlag::Typeless)) {
        AppendImGuiTextureFlagName(text, textSize, hasText, RHI::TextureFlag::Typeless);
    }
    if (BE1::HasFlag(flags, RHI::TextureFlag::ShaderResource)) {
        AppendImGuiTextureFlagName(text, textSize, hasText, RHI::TextureFlag::ShaderResource);
    }
    if (BE1::HasFlag(flags, RHI::TextureFlag::UnorderedAccess)) {
        AppendImGuiTextureFlagName(text, textSize, hasText, RHI::TextureFlag::UnorderedAccess);
    }
    if (BE1::HasFlag(flags, RHI::TextureFlag::SkipDefaultViews)) {
        AppendImGuiTextureFlagName(text, textSize, hasText, RHI::TextureFlag::SkipDefaultViews);
    }

    if (!hasText) {
        BE1::Str::Copynz(text, "Invalid", static_cast<int>(textSize));
    }
}

bool App::DrawImGuiTexturePreview(const RHI::Texture *texture, RHI::ViewID viewID, float maxPreviewSize, bool center, uint32_t arraySlice) {
    if (!texture || maxPreviewSize <= 0.0f) {
        return false;
    }

    RHI::TextureViewInfo viewInfo;
    const bool hasViewInfo = texture->GetViewInfo(RHI::ViewType::SRV, viewID, viewInfo);
    const uint64_t textureID = RHI::renderer->GetImGuiTextureID(texture, viewID, arraySlice, false);
    const uint32_t previewWidth = hasViewInfo ? viewInfo.width : texture->GetWidth();
    const uint32_t previewHeight = hasViewInfo ? viewInfo.height : texture->GetHeight();
    if (textureID == 0 || previewWidth == 0 || previewHeight == 0) {
        return false;
    }

    const float previewAspectRatio = static_cast<float>(previewWidth) / previewHeight;
    ImVec2 previewSize;
    if (previewAspectRatio > 1.0f) {
        previewSize.x = maxPreviewSize;
        previewSize.y = maxPreviewSize / previewAspectRatio;
    } else {
        previewSize.x = maxPreviewSize * previewAspectRatio;
        previewSize.y = maxPreviewSize;
    }

    const ImVec2 previewFrameSize(maxPreviewSize, maxPreviewSize);
    if (center) {
        const float availableWidth = ImGui::GetContentRegionAvail().x;
        if (availableWidth > previewFrameSize.x) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (availableWidth - previewFrameSize.x) * 0.5f);
        }
    }

    const ImVec2 framePos = ImGui::GetCursorScreenPos();
    const ImVec2 imagePos(
        framePos.x + (previewFrameSize.x - previewSize.x) * 0.5f,
        framePos.y + (previewFrameSize.y - previewSize.y) * 0.5f);

    ImDrawList *drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(
        framePos,
        ImVec2(framePos.x + previewFrameSize.x, framePos.y + previewFrameSize.y),
        IM_COL32(0, 0, 0, 0));
    drawList->AddImage(
        (ImTextureID)(UINT64)textureID,
        imagePos,
        ImVec2(imagePos.x + previewSize.x, imagePos.y + previewSize.y));
    ImGui::Dummy(previewFrameSize);

    return true;
}

enum class ImGuiAtmosphereLUT { Transmittance, MultipleScattering, SkyView };

struct ImGuiAtmospherePreview {
    const FrameAtmosphereSky *sky;
    ImGuiAtmosphereLUT type;
    uint32_t lightIndex;
};

static void ResolveImGuiAtmospherePreview(const ImDrawList *drawList, const ImDrawCmd *command) {
    const auto &preview = *static_cast<const ImGuiAtmospherePreview *>(command->UserCallbackData);
    ImDrawCmd *imageCommand = const_cast<ImDrawCmd *>(command + 1);
    if (imageCommand >= drawList->CmdBuffer.Data + drawList->CmdBuffer.Size || imageCommand->UserCallback) {
        return;
    }

    // LUT 는 렌더 스레드에서 생성/교체된다. 캡처된 UI 명령을 실행할 때 조회하여 메인 스레드와의 경쟁을 피한다.
    // sky 는 이 UI 명령과 같은 RenderFrame 에 속하며, 프레임이 끝날 때까지 LUT 의 수명을 유지한다.
    const RHI::Texture *texture = nullptr;
    switch (preview.type) {
    case ImGuiAtmosphereLUT::Transmittance:
        texture = preview.sky->transmittanceLUT ? preview.sky->transmittanceLUT->GetTexture() : nullptr;
        break;
    case ImGuiAtmosphereLUT::MultipleScattering:
        texture = preview.sky->multipleScatteringLUT ? preview.sky->multipleScatteringLUT->GetTexture() : nullptr;
        break;
    case ImGuiAtmosphereLUT::SkyView:
        texture = preview.sky->atmosphereLights[preview.lightIndex].skyViewLUT ? preview.sky->atmosphereLights[preview.lightIndex].skyViewLUT->GetTexture() : nullptr;
        break;
    }
    // MS 의 A 는 진단용 f_ms 이므로 기존 미리보기처럼 alpha blending 없이 RGB 를 표시한다.
    const uint64_t textureID = texture ? RHI::renderer->GetImGuiTextureID(texture, RHI::ViewID::PrimaryID, 0, false) : 0;
    if (textureID) {
        imageCommand->TexRef = ImTextureRef(static_cast<ImTextureID>(textureID));
    } else {
        imageCommand->ElemCount = 0;
    }
}

static void EndImGuiAtmospherePreview(const ImDrawList *, const ImDrawCmd *) {
    // 이미지 뒤의 UI 명령과 병합되지 않도록 콜백 경계를 유지한다.
}

static void DrawImGuiAtmospherePreview(const FrameAtmosphereSky &sky, const AtmosphereLUTSettings &settings, ImGuiAtmosphereLUT type, uint32_t lightIndex = AtmosphereLightIndex::Sun) {
    uint32_t width, height;
    const char *label;
    switch (type) {
    case ImGuiAtmosphereLUT::Transmittance:
        width = settings.transmittance.width;
        height = settings.transmittance.height;
        label = "Transmittance";
        break;
    case ImGuiAtmosphereLUT::MultipleScattering:
        width = settings.multipleScattering.width;
        height = settings.multipleScattering.height;
        label = "Multiple scattering (unit sunlight)";
        break;
    default:
        width = settings.skyView.width;
        height = settings.skyView.height;
        label = lightIndex == AtmosphereLightIndex::Sun ? "SkyView (unit sunlight)" : "SkyView (unit moonlight)";
        break;
    }
    ImGui::Text("%s: %u x %u", label, width, height);
    const float previewWidth = BE1::Min(ImGui::GetFontSize() * 24.0f, ImGui::GetContentRegionAvail().x);
    if (previewWidth <= 0.0f) {
        return;
    }
    const ImVec2 size(previewWidth, previewWidth * height / width);
    const ImVec2 position = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    if (ImGui::IsItemVisible()) {
        ImDrawList *drawList = ImGui::GetWindowDrawList();
        const ImVec2 end(position.x + size.x, position.y + size.y);
        drawList->AddRectFilled(position, end, IM_COL32(0, 0, 0, 255));
        ImGuiAtmospherePreview preview{&sky, type, lightIndex};
        // 콜백 데이터는 ImGui 캡처 버퍼로 복사한다. GPU 복사나 렌더 스레드 대기 없이 기존 LUT 를 표시한다.
        drawList->AddCallback(ResolveImGuiAtmospherePreview, &preview, sizeof(preview));
        drawList->AddImage(ImTextureRef(static_cast<ImTextureID>(0)), position, end);
        drawList->AddCallback(EndImGuiAtmospherePreview);
    }
}

void App::BuildImGuiSkyAtmosphere() {
    const RenderFrame *frame = mainRenderContext->GetCurrentFrontendFrame();
    const RenderFrameSettings &frameSettings = frame->GetRenderFrameSettings();
    const AtmosphereLUTSettings &settings = frameSettings.atmosphereLUTSettings;
    const float itemWidth = ImGui::GetFontSize() * 12.0f;

    struct Resolution { uint32_t width, height; };
    static constexpr Resolution transmittanceSizes[] = {{256, 64}, {256, 128}, {512, 256}};
    static constexpr Resolution multipleScatteringSizes[] = {{16, 16}, {32, 32}, {64, 64}};
    static constexpr Resolution skyViewSizes[] = {{192, 108}, {200, 100}, {384, 216}, {768, 432}};
    const auto resolution = [itemWidth](const char *label, const auto &lut, BE1::TRangedCVar<int> &width, BE1::TRangedCVar<int> &height, const auto &sizes) {
        char current[32];
        BE1::Str::snPrintf(current, sizeof(current), "%u x %u", lut.width, lut.height);
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::BeginCombo(label, current)) {
            for (const auto &size : sizes) {
                char name[32];
                BE1::Str::snPrintf(name, sizeof(name), "%u x %u", size.width, size.height);
                const bool selected = lut.width == size.width && lut.height == size.height;
                if (ImGui::Selectable(name, selected)) {
                    width.Set(size.width);
                    height.Set(size.height);
                }
                if (selected) { ImGui::SetItemDefaultFocus(); }
            }
            ImGui::EndCombo();
        }
    };
    const auto samples = [itemWidth](const char *label, uint32_t count, BE1::TRangedCVar<int> &cvar) {
        char current[16];
        BE1::Str::snPrintf(current, sizeof(current), "%u", count);
        ImGui::SetNextItemWidth(itemWidth);
        if (ImGui::BeginCombo(label, current)) {
            for (uint32_t value : {32u, 64u, 128u, 256u, 512u}) {
                char name[16];
                BE1::Str::snPrintf(name, sizeof(name), "%u", value);
                const bool selected = count == value;
                if (ImGui::Selectable(name, selected)) { cvar.Set(value); }
                if (selected) { ImGui::SetItemDefaultFocus(); }
            }
            ImGui::EndCombo();
        }
    };
    resolution("Transmittance resolution", settings.transmittance, r_atmosphereTransmittanceLUTWidth, r_atmosphereTransmittanceLUTHeight, transmittanceSizes);
    samples("Transmittance samples", settings.transmittance.sampleCount, r_atmosphereTransmittanceLUTSampleCount);
    resolution("MS resolution", settings.multipleScattering, r_atmosphereMultipleScatteringLUTWidth, r_atmosphereMultipleScatteringLUTHeight, multipleScatteringSizes);
    samples("MS path samples", settings.multipleScattering.sampleCount, r_atmosphereMultipleScatteringLUTSampleCount);
    ImGui::SetItemTooltip("Integration segments along each direction. More samples improve accuracy and increase LUT generation cost.");
    ImGui::TextDisabled("MS directions: %u", AtmosphereMultipleScatteringDirectionCount);
    resolution("SkyView resolution", settings.skyView, r_atmosphereSkyViewLUTWidth, r_atmosphereSkyViewLUTHeight, skyViewSizes);
    samples("SkyView samples", settings.skyView.sampleCount, r_atmosphereSkyViewLUTSampleCount);

    if (ImGui::TreeNode("LUT previews")) {
        const FrameAtmosphereSky *sky = nullptr;
        for (uint32_t i = 0; i < frame->NumFrameCameras(); ++i) {
            const FrameCamera &camera = frame->GetFrameCameras()[i];
            if (!camera.is2D && camera.atmosphereSky.transmittanceLUT && camera.atmosphereSky.pso) {
                sky = &camera.atmosphereSky;
            }
        }
        if (sky) {
            DrawImGuiAtmospherePreview(*sky, settings, ImGuiAtmosphereLUT::Transmittance);
            if (sky->multipleScatteringLUT) {
                DrawImGuiAtmospherePreview(*sky, settings, ImGuiAtmosphereLUT::MultipleScattering);
            }
            for (uint32_t lightIndex = 0; lightIndex < AtmosphereMaxLights; ++lightIndex) {
                if (sky->atmosphereLights[lightIndex].skyViewLUT) {
                    DrawImGuiAtmospherePreview(*sky, settings, ImGuiAtmosphereLUT::SkyView, lightIndex);
                }
            }
        } else {
            ImGui::TextDisabled("No active atmosphere sky for this frame.");
        }
        ImGui::TreePop();
    }

    ImGui::SeparatorText("Aerial Perspective");
    ImGui::PushItemWidth(itemWidth);
    int apMode = static_cast<int>(frameSettings.apMode);
    if (ImGui::Combo("AP mode", &apMode, "Auto\0LUT\0Ray Marching\0")) {
        r_atmosphereAerialPerspectiveMode.Set(apMode);
    }
    ImGui::SetItemTooltip("Auto uses the LUT inside the atmosphere and switches to per-pixel ray marching above it. Enable Aerial Perspective in Scene > Sky Atmosphere.");

    // 하늘 배경을 그리지 않는 카메라도 표면에 AP 를 적용할 수 있다. 마지막 3D 뷰의 선택 결과를 표시한다.
    AerialPerspectivePath apPath = AerialPerspectivePath::None;
    float apStartDistance = 0.0f;
    for (uint32_t i = frame->NumFrameCameras(); i > 0; --i) {
        const FrameCamera &camera = frame->GetFrameCameras()[i - 1];
        if (!camera.is2D) {
            apPath = camera.atmosphereSky.apPath;
            apStartDistance = camera.atmosphereSky.apStartDistance;
            break;
        }
    }
    ImGui::TextDisabled("%s", apPath == AerialPerspectivePath::LUT ? "This view uses the AP LUT." :
        apPath == AerialPerspectivePath::RayMarching ? "This view uses ray marching." : "AP is inactive in this view.");

    ImGui::BeginDisabled(apMode == static_cast<int>(AerialPerspectiveMode::RayMarching));
    const auto &apLUT = settings.aerialPerspective;
    // 크기를 드래그할 때마다 3D 텍스처를 재생성하지 않도록 편집이 끝나면 반영한다.
    const auto lutDimension = [](const char *label, uint32_t current, BE1::TRangedCVar<int> &cvar) {
        ImGuiStorage *storage = ImGui::GetStateStorage();
        const ImGuiID id = ImGui::GetID(label);
        const int pending = storage->GetInt(id);
        int value = pending ? pending : static_cast<int>(current);
        ImGui::SliderInt(label, &value, cvar.GetMinValue(), cvar.GetMaxValue(), "%d", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            cvar.Set(value);
        }
        const int next = ImGui::IsItemActive() ? value : 0;
        if (next != pending) {
            storage->SetInt(id, next);
        }
    };
    lutDimension("LUT width", apLUT.width, r_atmosphereAerialPerspectiveLUTWidth);
    lutDimension("LUT height", apLUT.height, r_atmosphereAerialPerspectiveLUTHeight);
    lutDimension("LUT slice count", apLUT.sliceCount, r_atmosphereAerialPerspectiveLUTSliceCount);
    ImGui::SetItemTooltip("Number of depth intervals. The 3D texture stores one extra slice at the AP start distance.");

    float maxDistance = apLUT.maxDistance;
    if (ImGui::SliderFloat("LUT max distance", &maxDistance,
        r_atmosphereAerialPerspectiveLUTMaxDistance.GetMinValue(), r_atmosphereAerialPerspectiveLUTMaxDistance.GetMaxValue(),
        "%.2f km", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic)) {
        r_atmosphereAerialPerspectiveLUTMaxDistance.Set(maxDistance);
    }
    ImGui::SetItemTooltip("Distance from the camera to the last LUT slice. A shorter range gives finer detail near the camera.");
    if (apPath != AerialPerspectivePath::RayMarching && apStartDistance >= BE1::KmToUnit(maxDistance)) {
        ImGui::TextColored(ImGuiWarningTextColor, "LUT max distance must exceed the AP start distance (%.3f km).", BE1::UnitToKm(apStartDistance));
    }

    int samplesPerSlice = static_cast<int>(apLUT.samplesPerSlice);
    if (ImGui::SliderInt("LUT samples per slice", &samplesPerSlice,
        r_atmosphereAerialPerspectiveLUTSamplesPerSlice.GetMinValue(), r_atmosphereAerialPerspectiveLUTSamplesPerSlice.GetMaxValue(),
        "%d", ImGuiSliderFlags_AlwaysClamp)) {
        r_atmosphereAerialPerspectiveLUTSamplesPerSlice.Set(samplesPerSlice);
    }
    ImGui::SetItemTooltip("Each successive slice adds this many integration samples along the ray.");
    ImGui::EndDisabled();

    ImGui::BeginDisabled(apMode == static_cast<int>(AerialPerspectiveMode::LUT));
    const auto &rayMarching = frameSettings.apRayMarchingSettings;
    int minSamples = static_cast<int>(rayMarching.sampleCountMin);
    int maxSamples = static_cast<int>(rayMarching.sampleCountMax);
    if (ImGui::DragIntRange2("Ray marching samples", &minSamples, &maxSamples, 0.25f,
        r_atmosphereAerialPerspectiveRayMarchingSampleCountMin.GetMinValue(), r_atmosphereAerialPerspectiveRayMarchingSampleCountMax.GetMaxValue(),
        "Min %d", "Max %d", ImGuiSliderFlags_AlwaysClamp)) {
        r_atmosphereAerialPerspectiveRayMarchingSampleCountMin.Set(minSamples);
        r_atmosphereAerialPerspectiveRayMarchingSampleCountMax.Set(maxSamples);
    }
    ImGui::SetItemTooltip("Longer paths through the atmosphere use more samples. Set both values equal for a fixed sample count.");

    float distance = rayMarching.distanceToSampleCountMax;
    if (ImGui::SliderFloat("Max samples at", &distance,
        r_atmosphereAerialPerspectiveRayMarchingDistanceToSampleCountMax.GetMinValue(), r_atmosphereAerialPerspectiveRayMarchingDistanceToSampleCountMax.GetMaxValue(),
        "%.2f km", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic)) {
        r_atmosphereAerialPerspectiveRayMarchingDistanceToSampleCountMax.Set(distance);
    }
    ImGui::SetItemTooltip("Only the path inside the atmosphere after AP Start Distance counts. Longer rays keep using the maximum sample count.");
    ImGui::EndDisabled();
    ImGui::PopItemWidth();
}

void App::BuildImGuiShadowAtlasPreview() {
    RenderFrame *frame = mainRenderContext->GetCurrentFrontendFrame();
    const FrameCamera *camera = nullptr;
    for (uint32_t cameraIndex = 0; cameraIndex < frame->NumFrameCameras(); ++cameraIndex) {
        if (!frame->GetFrameCameras()[cameraIndex].is2D) {
            camera = &frame->GetFrameCameras()[cameraIndex];
        }
    }

    // 마지막 3D 카메라의 atlas 와 해당 프레임의 타일 경계를 표시한다.
    const FrameShadowAtlas *shadowAtlas = camera ? camera->frameShadowAtlas : nullptr;
    if (!shadowAtlas || shadowAtlas->size == 0) {
        ImGui::TextDisabled("No active local shadow atlas for this frame.");
        return;
    }

    uint64_t usedArea = 0;
    for (uint32_t shadowViewIndex = 0; shadowViewIndex < shadowAtlas->numShadowViews; ++shadowViewIndex) {
        const FrameLocalShadowView &view = shadowAtlas->shadowViews[shadowViewIndex];
        const BE1::Rect &rect = view.tileRect;
        usedArea += static_cast<uint64_t>(rect.w) * rect.h;
    }
    const float occupancy = 100.0f * static_cast<float>(usedArea) / (static_cast<uint64_t>(shadowAtlas->size) * shadowAtlas->size);
    ImGui::Text("Atlas: %u x %u | Used: %.1f%%", shadowAtlas->size, shadowAtlas->size, occupancy);
    ImGui::Text("Camera %u | Lights: %u | Views: %u / %u", camera->index, shadowAtlas->numShadows, shadowAtlas->numShadowViews, shadowAtlas->maxShadowViews);

    static bool showTileBounds = true;
    ImGui::Checkbox("Show tile bounds##ShadowAtlas", &showTileBounds);

    const float previewSize = BE1::Min(ImGui::GetFontSize() * 24.0f, ImGui::GetContentRegionAvail().x);
    if (previewSize <= 0.0f ||
        RHI::renderer->GetImGuiTextureID(shadowAtlas->shadowTexture, shadowAtlas->shadowSRV, 0, false) == 0) {
        ImGui::TextDisabled("Atlas depth preview is unavailable.");
        return;
    }

    const float availableWidth = ImGui::GetContentRegionAvail().x;
    if (availableWidth > previewSize) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (availableWidth - previewSize) * 0.5f);
    }
    ImGui::Dummy(ImVec2(previewSize, previewSize));
    frame->SetShadowAtlasDebugPreview(shadowAtlas);

    const ImVec2 imageMin = ImGui::GetItemRectMin();
    const ImVec2 imageMax = ImGui::GetItemRectMax();
    const bool imageHovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const float scale = previewSize / shadowAtlas->size;
    const float invAtlasSize = 1.0f / shadowAtlas->size;
    ImDrawList *drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(imageMin, imageMax, IM_COL32(0, 0, 0, 255));

    for (uint32_t shadowIndex = 0; shadowIndex < shadowAtlas->numShadows; ++shadowIndex) {
        const FrameLocalShadow &shadow = shadowAtlas->shadows[shadowIndex];
        const FrameLocalShadowView *views = &shadowAtlas->shadowViews[shadow.firstShadowView];

        // 현재 라이트 설정 대신 depth 기록 당시의 투영 계수를 사용한다.
        float depthLinearizeK;
        if (shadow.numShadowViews == 6) {
            depthLinearizeK = -shadow.pointDepthScaleBias.x;
        } else {
            // Row 2.xyz = forward * depthScale, row 3.xyz = unit forward.
            const BE1::Mat4 &matrix = views[0].viewProjMatrix;
            depthLinearizeK = -matrix[2].ToVec3().Dot(matrix[3].ToVec3());
        }
        if (!(depthLinearizeK > 0.0f)) {
            continue;
        }
        // Near <= far / 2 이므로 k <= 1. 행렬 내적의 반올림 오차만 제한한다.
        depthLinearizeK = BE1::Min(depthLinearizeK, 1.0f);

        const uint64_t textureID = RHI::renderer->GetImGuiTextureID(
            shadowAtlas->shadowTexture, shadowAtlas->shadowSRV, 0, false, depthLinearizeK);
        if (textureID == 0) {
            continue;
        }

        for (uint32_t viewIndex = 0; viewIndex < shadow.numShadowViews; ++viewIndex) {
            const BE1::Rect &rect = views[viewIndex].tileRect;
            if (rect.w <= 0 || rect.h <= 0) {
                continue;
            }

            const ImVec2 tileMin(imageMin.x + rect.x * scale, imageMin.y + rect.y * scale);
            const ImVec2 tileMax(tileMin.x + rect.w * scale, tileMin.y + rect.h * scale);
            const ImVec2 uvMin(rect.x * invAtlasSize, rect.y * invAtlasSize);
            const ImVec2 uvMax((rect.x + rect.w) * invAtlasSize, (rect.y + rect.h) * invAtlasSize);
            drawList->AddImage((ImTextureID)(UINT64)textureID, tileMin, tileMax, uvMin, uvMax);
        }
    }

    drawList->AddRect(imageMin, imageMax, IM_COL32(160, 160, 160, 255));

    if (showTileBounds && shadowAtlas->numShadowViews > 0) {
        static const char *faceNames[] = {"+X", "-X", "+Y", "-Y", "+Z", "-Z", "Spot"};
        constexpr uint32_t spotFaceIndex = COUNT_OF(faceNames) - 1;
        for (uint32_t shadowViewIndex = 0; shadowViewIndex < shadowAtlas->numShadowViews; ++shadowViewIndex) {
            const FrameLocalShadowView &shadowView = shadowAtlas->shadowViews[shadowViewIndex];
            if (shadowView.tileRect.w <= 0 || shadowView.tileRect.h <= 0 || shadowView.shadowIndex >= shadowAtlas->numShadows) {
                continue;
            }
            const FrameLocalShadow &shadow = shadowAtlas->shadows[shadowView.shadowIndex];
            const bool point = shadow.light->type == RenderLight::Type::Point;
            const ImU32 color = point ? IM_COL32(255, 176, 64, 255) : IM_COL32(64, 224, 255, 255);
            const ImVec2 tileMin(imageMin.x + shadowView.tileRect.x * scale, imageMin.y + shadowView.tileRect.y * scale);
            const ImVec2 tileMax(tileMin.x + shadowView.tileRect.w * scale, tileMin.y + shadowView.tileRect.h * scale);
            drawList->AddRect(tileMin, tileMax, color);

            const float border = shadowView.borderTexels * scale;
            if (border >= 1.0f && border * 2.0f < tileMax.x - tileMin.x) {
                drawList->AddRect(ImVec2(tileMin.x + border, tileMin.y + border), ImVec2(tileMax.x - border, tileMax.y - border), IM_COL32(255, 255, 255, 100));
            }

            if (imageHovered && mouse.x >= tileMin.x && mouse.x < tileMax.x && mouse.y >= tileMin.y && mouse.y < tileMax.y) {
                const uint32_t faceIndex = point && shadowView.faceIndex < spotFaceIndex ? shadowView.faceIndex : spotFaceIndex;
                const char *faceName = faceNames[faceIndex];
                ImGui::BeginTooltip();
                ImGui::Text("Light %u | %s | View %u", shadow.light->index, faceName, shadowViewIndex);
                ImGui::Text("Tile: (%d, %d), %d x %d | Border: %u", shadowView.tileRect.x, shadowView.tileRect.y, shadowView.tileRect.w, shadowView.tileRect.h, shadowView.borderTexels);
                ImGui::Text("Resolution: %u requested, %u allocated", shadow.requestedResolution, shadow.resolution);
                ImGui::Text("Projected light size: %u px (render resolution)", shadow.light->projectedSize);
                ImGui::Text("Depth: %s", shadow.updateDepth ? "Update scheduled this frame" : "Reuse previous result");
                if (shadow.updateDepth) {
                    ImGui::Text("Surfaces: %u | Draw surfaces: %u", shadowView.numShadowSurfs, shadowView.renderPass.numDrawSurfs);
                }
                ImGui::EndTooltip();
            }
        }
    }
}

void App::BuildImGuiTextureViewer() {
    static int selectedTextureIndex = 0;
    static int selectedViewIndex = 0;
    static int selectedSlice = 0;

    constexpr int MaxTextureViewerEntries = 32;
    ImGuiTextureViewerEntry entries[MaxTextureViewerEntries];
    int entryCount = 0;

    if (renderCamera) {
        const RHI::Texture *colorTexture = renderCamera->GetResolvedColorTexture();
        if (!colorTexture) {
            colorTexture = renderCamera->GetColorTexture();
        }
        const RHI::Texture *depthTexture = renderCamera->GetDepthTexture();
        const RHI::Texture *normalRoughnessTexture = renderCamera->GetResolvedNormalRoughnessTexture();
        if (!normalRoughnessTexture) {
            normalRoughnessTexture = renderCamera->GetNormalRoughnessTexture();
        }
        const RHI::Texture *velocityTexture = renderCamera->GetResolvedVelocityTexture();
        if (!velocityTexture) {
            velocityTexture = renderCamera->GetVelocityTexture();
        }

        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Color", colorTexture);
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Depth", depthTexture);
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "SSR Hi-Z", renderCamera->GetSSRHiZResources().GetTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "SSR Scene Color History", renderCamera->GetSSRSceneColorHistoryResources().GetRadianceTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "SSR Radiance Pyramid", renderCamera->GetSSRSceneColorHistoryResources().GetRadiancePyramidTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "SSR History Depth Extrema", renderCamera->GetSSRSceneColorHistoryResources().GetDepthExtremaTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "SSR Trace", renderCamera->GetSSRTraceTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "SSR Receiver Surface", renderCamera->GetSSRReceiverSurfaceTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "SSR Resolve Reflection", renderCamera->GetSSRResolveReflectionTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "SSR Temporal Reflection", renderCamera->GetLastSSRTemporalReflectionTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "SSR Upsampled Reflection", renderCamera->GetSSRUpsampledReflectionTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Transparent SSR Depth", renderCamera->GetCurrentTransparentSSRDepthTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Transparent SSR Normal / Roughness", renderCamera->GetTransparentSSRNormalRoughnessTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Transparent SSR Velocity", renderCamera->GetTransparentSSRVelocityTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Transparent SSR Temporal Reflection", renderCamera->GetPreviousTransparentSSRTemporalReflectionTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Transparent SSR Upsampled Reflection", renderCamera->GetTransparentSSRUpsampledReflectionTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "AO Final", renderCamera->GetAOTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Velocity", velocityTexture);
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Normal / Roughness", normalRoughnessTexture);
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Post Process Color", renderCamera->GetPostProcessColorTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Bloom Down", renderCamera->GetBloomResources().GetBloomDownTexture());
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Bloom Up", renderCamera->GetBloomResources().GetBloomUpTexture(), 1);

        const SharedPtr<Texture> &bloomDirtMaskTexture = renderCamera->GetBloomResources().GetBloomDirtMaskTexture();
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Bloom Dirt Mask", bloomDirtMaskTexture ? bloomDirtMaskTexture->GetReadyRHITexture() : nullptr);

        const SharedPtr<Texture> &fftBloomKernelTexture = renderCamera->GetBloomResources().GetFFTBloomKernelTexture();
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "FFT Bloom Kernel", fftBloomKernelTexture ? fftBloomKernelTexture->GetReadyRHITexture() : nullptr);
        AddImGuiTextureViewerEntry(entries, MaxTextureViewerEntries, entryCount, "Bloom Convolution Output", renderCamera->GetBloomResources().GetFFTBloomConvolutionOutputTexture());
    }

    if (entryCount == 0) {
        ImGui::TextColored(ImGuiWarningTextColor, "No texture is available.");
        return;
    }

    selectedTextureIndex = BE1::Min(BE1::Max(selectedTextureIndex, 0), entryCount - 1);

    const float fontSize = ImGui::GetFontSize();
    ImGui::SetNextItemWidth(fontSize * 18.0f);
    if (ImGui::BeginCombo("Texture", entries[selectedTextureIndex].label)) {
        for (int entryIndex = 0; entryIndex < entryCount; ++entryIndex) {
            const bool selected = selectedTextureIndex == entryIndex;
            if (ImGui::Selectable(entries[entryIndex].label, selected)) {
                selectedTextureIndex = entryIndex;
                selectedViewIndex = 0;
                selectedSlice = 0;
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    const ImGuiTextureViewerEntry &entry = entries[selectedTextureIndex];
    const RHI::Texture *texture = entry.texture;
    const uint32_t viewCount = entry.viewCount;
    selectedViewIndex = BE1::Min(BE1::Max(selectedViewIndex, 0), static_cast<int>(viewCount) - 1);

    if (viewCount > 1) {
        ImGui::SetNextItemWidth(fontSize * 12.0f);
        char viewSliderLabel[32];
        BE1::Str::snPrintf(viewSliderLabel, static_cast<int>(sizeof(viewSliderLabel)), "View (0..%u)", viewCount - 1);
        ImGui::SliderInt(viewSliderLabel, &selectedViewIndex, 0, static_cast<int>(viewCount) - 1);
    }

    const RHI::ViewID viewID = texture->GetViewID(RHI::ViewType::SRV, selectedViewIndex);
    RHI::TextureViewInfo viewInfo;
    const bool hasViewInfo = texture->GetViewInfo(RHI::ViewType::SRV, viewID, viewInfo);

    if (texture->type == RHI::TextureType::Texture2DArray && hasViewInfo && viewInfo.sliceCount > 0) {
        const int firstSlice = static_cast<int>(viewInfo.firstSlice);
        const int lastSlice = static_cast<int>(viewInfo.firstSlice + viewInfo.sliceCount - 1);
        selectedSlice = BE1::Min(BE1::Max(selectedSlice, firstSlice), lastSlice);

        if (firstSlice != lastSlice) {
            ImGui::SetNextItemWidth(fontSize * 12.0f);
            char sliceSliderLabel[32];
            BE1::Str::snPrintf(sliceSliderLabel, static_cast<int>(sizeof(sliceSliderLabel)), "Slice (%i..%i)", firstSlice, lastSlice);
            ImGui::SliderInt(sliceSliderLabel, &selectedSlice, firstSlice, lastSlice);
        }
    } else {
        selectedSlice = 0;
    }

    ImGui::Separator();
    ImGui::Text("Type: %s, Format: %s", RHI::Renderer::TextureTypeName(texture->type), RHI::Renderer::FormatName(texture->GetFormat()));
    ImGui::Text("Size: %u x %u x %u", texture->GetWidth(), texture->GetHeight(), texture->GetDepth());
    ImGui::Text("Array: %u, Mips: %u, Samples: %u", texture->GetArraySize(), texture->GetMipLevelCount(), texture->GetSampleCount());

    char flagsText[128];
    TextureFlagsToText(texture->flags, flagsText, sizeof(flagsText));
    ImGui::TextUnformatted("Flags:");
    ImGui::SameLine();
    ImGui::TextUnformatted(flagsText);

    if (hasViewInfo) {
        ImGui::Text("View ID: %u", viewInfo.viewID.value);
        if (viewInfo.format != texture->GetFormat()) {
            ImGui::Text("View Format: %s", RHI::Renderer::FormatName(viewInfo.format));
        }
        if (viewInfo.sliceCount > 1) {
            ImGui::Text("View Slice Range: %u..%u (%u)", viewInfo.firstSlice, viewInfo.firstSlice + viewInfo.sliceCount - 1, viewInfo.sliceCount);
        } else {
            ImGui::Text("View Slice: %u", viewInfo.firstSlice);
        }
        if (viewInfo.mipCount > 1) {
            ImGui::Text("View Mip Range: %u..%u (%u)", viewInfo.firstMipLevel, viewInfo.firstMipLevel + viewInfo.mipCount - 1, viewInfo.mipCount);
        } else {
            ImGui::Text("View Mip: %u", viewInfo.firstMipLevel);
        }
        ImGui::Text("View Size: %u x %u x %u", viewInfo.width, viewInfo.height, viewInfo.depth);
    } else {
        ImGui::Text("View ID: %u", viewID.value);
    }

    if (!DrawImGuiTexturePreview(texture, viewID, fontSize * 24.0f, true, static_cast<uint32_t>(selectedSlice))) {
        ImGui::TextColored(ImGuiWarningTextColor, "Preview is unavailable.");
    }
}

void App::BuildImGuiOverlay() {
    UpdateImGuiStatsPlotHistory();

    const float fontSize = ImGui::GetFontSize();

    //ImGui::StyleColorsClassic();
    //ImGui::StyleColorsLight();
    ImGui::StyleColorsDark();

    const auto roundedCollapsingHeader = [fontSize](const char *label) {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, fontSize * 0.25f);
        const bool isOpen = ImGui::CollapsingHeader(label);
        ImGui::PopStyleVar();
        return isOpen;
    };
    bool hiZDebugPreviewOpen = false;

    const float panelWidth = fontSize * 29.0f;
    ImGui::SetNextWindowSizeConstraints(ImVec2(panelWidth, fontSize * 8.0f), ImVec2(panelWidth, FLT_MAX));
    ImGui::Begin("Blueshift Renderer Demo", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_HorizontalScrollbar);

    // 한 줄짜리 위젯 때문에 가로 스크롤이 생겨도 일반 텍스트는 패널의 표시 폭에 맞춰 줄바꿈한다.
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x);

    if (ImGui::BeginTabBar("Tabs")) {
        if (ImGui::BeginTabItem("Scene")) {
            const float itemWidth = fontSize * 17.0f;
            int selectedSceneIndex = pendingSceneIndex != -1 ? pendingSceneIndex : sceneIndex;
            ImGui::SetNextItemWidth(itemWidth);
            if (ImGui::BeginCombo("Scene", SceneRegistry::GetName(selectedSceneIndex))) {
                for (int index = 0; index < SceneRegistry::GetCount(); ++index) {
                    const bool selected = index == selectedSceneIndex;
                    if (ImGui::Selectable(SceneRegistry::GetName(index), selected)) {
                        RequestSceneChange(index);
                        selectedSceneIndex = index;
                    }

                    if (selected) {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }

            ImGui::Separator();

            ImGui::TextUnformatted("Camera Mode");
            if (ImGui::RadioButton("Orbit", cameraControlMode == CameraControlMode::Orbit)) {
                SetCameraControlMode(CameraControlMode::Orbit);
            }
            ImGui::SameLine();
            if (ImGui::RadioButton("Fly", cameraControlMode == CameraControlMode::Fly)) {
                SetCameraControlMode(CameraControlMode::Fly);
            }

            ImGui::SetNextItemWidth(itemWidth);
            ImGui::SliderFloat("FOV", &cameraReferenceFovX, 10.0f, 150.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SetItemTooltip("Horizontal field of view at 16:9. Other aspect ratios keep the same vertical field of view. Ctrl+click to enter a value.");

            if (cameraControlMode == CameraControlMode::Fly) {
                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::DragFloat("Fly Speed", &cameraFlySpeed, 1.0f, 1.0f, 1000.0f, "%.1f")) {
                    cameraFlySpeed = BE1::Max(cameraFlySpeed, 1.0f);
                }
            }

            ImGui::Separator();

            if (pendingSceneIndex == -1) {
                scene->BuildImGui();
            }

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Render")) {
            bool showFps = app_showFps.Get();
            if (ImGui::Checkbox("Show FPS", &showFps)) {
                app_showFps.Set(showFps);
            }

            bool showRenderStats = app_showStats.Get();
            if (ImGui::Checkbox("Show statistics", &showRenderStats)) {
                app_showStats.Set(showRenderStats);
            }

            bool showLights = r_showLights2.Get();
            if (ImGui::Checkbox("Show lights", &showLights)) {
                r_showLights2.Set(showLights);
            }

            bool showLocalFogVolumes = r_showLocalFogVolumes.Get();
            if (ImGui::Checkbox("Show local fog volumes", &showLocalFogVolumes)) {
                r_showLocalFogVolumes.Set(showLocalFogVolumes);
            }
            ImGui::SetItemTooltip("Active volumes in the fog range: cyan spheres and orange boxes. White lines mark the inner fade boundary (a cross when collapsed to a point). The band between the boundaries fades toward the outside. Also shown when Volumetric Fog is off.");

            if (ImGui::Button(imguiShowStatsPlotWindow ? "Hide Frame Timing" : "Show Frame Timing")) {
                imguiShowStatsPlotWindow = !imguiShowStatsPlotWindow;
            }

            static constexpr int msaaSampleCounts[] = { 1, 2, 4, 8 };
            int msaaSampleCount = r_msaa.Get();
            int msaaSampleCountIndex = msaaSampleCount >= 8 ? 3 : (msaaSampleCount >= 4 ? 2 : (msaaSampleCount >= 2 ? 1 : 0));
            ImGui::SetNextItemWidth(fontSize * 12.0f);
            if (ImGui::Combo("MSAA", &msaaSampleCountIndex,
                "Off\0"
                "2x\0"
                "4x\0"
                "8x\0")) {
                r_msaa.Set(msaaSampleCounts[msaaSampleCountIndex]);
            }

            bool meshLOD = r_meshLOD.Get();
            if (ImGui::Checkbox("Mesh LOD", &meshLOD)) {
                r_meshLOD.Set(meshLOD);
            }
            ImGui::SetItemTooltip("When disabled, meshes and shadows use LOD0, including explicitly selected LODs.");

            ImGui::BeginDisabled(!meshLOD);
            float meshLODPixelError = r_meshLODPixelError2.Get();
            ImGui::SetNextItemWidth(fontSize * 12.0f);
            if (ImGui::SliderFloat("Mesh LOD Pixel Error", &meshLODPixelError, 0.0f, 16.0f, "%.1f px", ImGuiSliderFlags_AlwaysClamp)) {
                r_meshLODPixelError2.Set(meshLODPixelError);
            }
            ImGui::SetItemTooltip("Automatic LOD only. Higher values allow coarser meshes.\n"
                "0 uses LOD0; explicitly selected LODs are unchanged.");
            ImGui::EndDisabled();

            const bool snapshotColorHalfResAvailable = msaaSampleCounts[msaaSampleCountIndex] == 1;
            ImGui::BeginDisabled(!snapshotColorHalfResAvailable);
            bool snapshotColorHalfRes = r_snapshotColorHalfRes.Get();
            if (ImGui::Checkbox("Half-resolution snapshot color", &snapshotColorHalfRes)) {
                r_snapshotColorHalfRes.Set(snapshotColorHalfRes);
            }
            ImGui::EndDisabled();

            if (roundedCollapsingHeader("Skip options##RenderSkipOptionsHeader")) {
                bool skipCulling = r_skipViewCulling.Get();
                if (ImGui::Checkbox("Skip view culling", &skipCulling)) {
                    r_skipViewCulling.Set(skipCulling);
                }

                bool skipDrawCamera2D = r_skipDrawCamera2D.Get();
                if (ImGui::Checkbox("Skip draw camera 2D", &skipDrawCamera2D)) {
                    r_skipDrawCamera2D.Set(skipDrawCamera2D);
                }

                bool skipDrawCamera3D = r_skipDrawCamera3D.Get();
                if (ImGui::Checkbox("Skip draw camera 3D", &skipDrawCamera3D)) {
                    r_skipDrawCamera3D.Set(skipDrawCamera3D);
                }
            }

            if (roundedCollapsingHeader("Display##DisplayHeader")) {
                bool vsync = r_vsync.Get();
                if (ImGui::Checkbox("VSync", &vsync)) {
                    r_vsync.Set(vsync);
                }

                bool hdrOutput = r_hdrOutput.Get();
                if (ImGui::Checkbox("HDR output", &hdrOutput)) {
                    r_hdrOutput.Set(hdrOutput);
                }
                if (hdrOutput) {
                    ImGui::Indent();
                    float hdrPaperWhiteNits = r_hdrPaperWhiteNits.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::SliderFloat("HDR paper white", &hdrPaperWhiteNits, r_hdrPaperWhiteNits.GetMinValue(), r_hdrPaperWhiteNits.GetMaxValue(), "%.0f nits")) {
                        r_hdrPaperWhiteNits.Set(hdrPaperWhiteNits);
                    }
                    ImGui::Unindent();
                }
            }

            if (roundedCollapsingHeader("Texture Sampling##TextureSamplingHeader")) {
                int textureFilterIndex = r_textureFilter.Get();
                const RHI::TextureFilter textureFilter = static_cast<RHI::TextureFilter>(textureFilterIndex);

                ImGui::SetNextItemWidth(fontSize * 14.0f);
                if (ImGui::BeginCombo("Texture filter", RHI::Renderer::TextureFilterName(textureFilter))) {
                    for (int index = 0; index < static_cast<int>(RHI::TextureFilter::Count); index++) {
                        const bool selected = textureFilterIndex == index;
                        if (ImGui::Selectable(RHI::Renderer::TextureFilterName(static_cast<RHI::TextureFilter>(index)), selected)) {
                            r_textureFilter.Set(index);
                        }
                        if (selected) {
                            ImGui::SetItemDefaultFocus();
                        }
                    }
                    ImGui::EndCombo();
                }

                int maxAnisotropy = r_textureMaxAnisotropy.Get();
                ImGui::SetNextItemWidth(fontSize * 14.0f);
                if (ImGui::SliderInt("Texture max anisotropy", &maxAnisotropy, r_textureMaxAnisotropy.GetMinValue(), r_textureMaxAnisotropy.GetMaxValue())) {
                    r_textureMaxAnisotropy.Set(maxAnisotropy);
                }
            }

            if (roundedCollapsingHeader("Texture Streaming##TextureStreamingHeader")) {
                int streamInDelay = r_textureStreamingStreamInDelay.Get();
                ImGui::SetNextItemWidth(fontSize * 6.0f);
                if (ImGui::InputInt("Texture stream-in delay", &streamInDelay)) {
                    r_textureStreamingStreamInDelay.Set(BE1::Max(0, streamInDelay));
                }

                int maxLevelReduction = r_textureStreamingMaxLevelReduction.Get();
                ImGui::SetNextItemWidth(fontSize * 6.0f);
                if (ImGui::SliderInt("Texture max level reduction", &maxLevelReduction, r_textureStreamingMaxLevelReduction.GetMinValue(), r_textureStreamingMaxLevelReduction.GetMaxValue())) {
                    r_textureStreamingMaxLevelReduction.Set(maxLevelReduction);
                }
            }

            if (roundedCollapsingHeader("Texture Viewer##TextureViewerHeader")) {
                BuildImGuiTextureViewer();
            }

            if (roundedCollapsingHeader("Lighting##LightingHeader")) {
                bool indirectLighting = r_indirectLighting.Get();
                if (ImGui::Checkbox("Indirect Lighting", &indirectLighting)) {
                    r_indirectLighting.Set(indirectLighting);
                }
                ImGui::SetItemTooltip("Enable environment lighting on surfaces and fog, and screen-space reflections on surfaces.");

                bool specularEnergyCompensation = r_specularEnergyCompensation2.Get();
                if (ImGui::Checkbox("Specular energy compensation", &specularEnergyCompensation)) {
                    r_specularEnergyCompensation2.Set(specularEnergyCompensation);
                }

                bool specularAA = r_specularAA.Get();
                if (ImGui::Checkbox("Specular AA", &specularAA)) {
                    r_specularAA.Set(specularAA);
                }

                ImGui::BeginDisabled(!specularAA);
                float specularAAVariance = r_specularAAVariance.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Specular AA Variance", &specularAAVariance, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
                    r_specularAAVariance.Set(specularAAVariance);
                }
                ImGui::SetItemTooltip("Normal variation scale. Higher values reduce specular aliasing more strongly.");

                float specularAALimit = r_specularAALimit.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Specular AA Limit", &specularAALimit, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
                    r_specularAALimit.Set(specularAALimit);
                }
                ImGui::SetItemTooltip("Maximum roughness correction. 0 disables the correction.");
                ImGui::EndDisabled();

                bool lightCullingZBin = r_lightCullingZBin.Get();
                if (ImGui::Checkbox("Light culling Z-bin", &lightCullingZBin)) {
                    r_lightCullingZBin.Set(lightCullingZBin);
                }

                int lightCullingDebugMode = r_lightCullingDebug.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::Combo("Light culling debug", &lightCullingDebugMode,
                    "Off\0"
                    "Tile mask\0"
                    "Tile mask + Z-bin\0")) {
                    r_lightCullingDebug.Set(lightCullingDebugMode);
                }
            }

            if (roundedCollapsingHeader("Sky Atmosphere##SkyAtmosphereHeader")) {
                BuildImGuiSkyAtmosphere();
            }

            const bool hiZHeaderOpen = roundedCollapsingHeader("Hi-Z##HiZHeader");
            hiZDebugPreviewOpen = hiZHeaderOpen;
            if (hiZHeaderOpen) {

                bool hiZOcclusionCulling = r_hiZOcclusionCulling.Get();
                if (ImGui::Checkbox("Hi-Z occlusion culling", &hiZOcclusionCulling)) {
                    r_hiZOcclusionCulling.Set(hiZOcclusionCulling);
                }

                bool hiZOcclusionCullingFreeze = r_hiZOcclusionCullingFreeze.Get();
                if (ImGui::Checkbox("Freeze Hi-Z occlusion culling", &hiZOcclusionCullingFreeze)) {
                    r_hiZOcclusionCullingFreeze.Set(hiZOcclusionCullingFreeze);
                }

                const RHI::Texture *hiZTexture = renderCamera ? renderCamera->GetHiZResources().GetTexture() : nullptr;
                const uint32_t hiZMipCount = renderCamera ? renderCamera->GetHiZResources().GetMipCount() : 0;
                if (hiZTexture && hiZMipCount > 0) {
                    const int maxHiZMipLevel = static_cast<int>(hiZMipCount) - 1;
                    int selectedHiZMipLevel = BE1::Clamp(r_hiZDebugPreviewMipLevel.Get(), 0, maxHiZMipLevel);

                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::SliderInt("Mip Level", &selectedHiZMipLevel, 0, maxHiZMipLevel)) {
                        r_hiZDebugPreviewMipLevel.Set(selectedHiZMipLevel);
                    } else if (selectedHiZMipLevel != r_hiZDebugPreviewMipLevel.Get()) {
                        r_hiZDebugPreviewMipLevel.Set(selectedHiZMipLevel);
                    }

                    ImGui::Spacing();
                    const RHI::Texture *hiZDebugPreviewTexture = renderCamera ? renderCamera->GetHiZResources().GetDebugPreviewTexture() : nullptr;
                    if (!DrawImGuiTexturePreview(hiZDebugPreviewTexture, RHI::ViewID::PrimaryID, fontSize * 24.0f, true)) {
                        ImGui::TextColored(ImGuiWarningTextColor, "Hi-Z preview is unavailable.");
                    }
                } else {
                    ImGui::TextColored(ImGuiWarningTextColor, "Hi-Z texture is unavailable.");
                }
            }

            if (roundedCollapsingHeader("Temporal AA##TemporalAAHeader")) {
                bool taa = r_taa.Get();
                if (ImGui::Checkbox("TAA", &taa)) {
                    r_taa.Set(taa);
                }

                bool taaJitter = r_taaJitter.Get();
                if (ImGui::Checkbox("TAA jitter", &taaJitter)) {
                    r_taaJitter.Set(taaJitter);
                }

                int taaJitterSampleCount = r_taaJitterSampleCount.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderInt("TAA jitter samples", &taaJitterSampleCount, r_taaJitterSampleCount.GetMinValue(), r_taaJitterSampleCount.GetMaxValue())) {
                    r_taaJitterSampleCount.Set(taaJitterSampleCount);
                }

                float taaHistoryWeight = r_taaHistoryWeight.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("TAA history weight", &taaHistoryWeight, r_taaHistoryWeight.GetMinValue(), r_taaHistoryWeight.GetMaxValue(), "%.3f")) {
                    r_taaHistoryWeight.Set(taaHistoryWeight);
                }

                float taaColorBoxSigma = r_taaColorBoxSigma.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("TAA color box sigma", &taaColorBoxSigma, r_taaColorBoxSigma.GetMinValue(), r_taaColorBoxSigma.GetMaxValue(), "%.3f")) {
                    r_taaColorBoxSigma.Set(taaColorBoxSigma);
                }

                float taaSubpixelWeight = r_taaSubpixelWeight.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("TAA subpixel weight", &taaSubpixelWeight, r_taaSubpixelWeight.GetMinValue(), r_taaSubpixelWeight.GetMaxValue(), "%.3f")) {
                    r_taaSubpixelWeight.Set(taaSubpixelWeight);
                }

                float taaLuminanceWeight = r_taaLuminanceWeight.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("TAA luminance weight", &taaLuminanceWeight, r_taaLuminanceWeight.GetMinValue(), r_taaLuminanceWeight.GetMaxValue(), "%.3f")) {
                    r_taaLuminanceWeight.Set(taaLuminanceWeight);
                }

                float taaDepthFallbackThreshold = r_taaDepthFallbackThreshold.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::DragFloat("TAA depth fallback threshold", &taaDepthFallbackThreshold, 0.05f, r_taaDepthFallbackThreshold.GetMinValue(), r_taaDepthFallbackThreshold.GetMaxValue(), "%.3f")) {
                    r_taaDepthFallbackThreshold.Set(taaDepthFallbackThreshold);
                }
            }

            if (roundedCollapsingHeader("Ambient Occlusion##AOHeader")) {
                int aoMode = r_ao.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::Combo("Ambient occlusion", &aoMode, "Off\0GTAO\0")) {
                    r_ao.Set(aoMode);
                }

                bool aoMultiBounce = r_aoMultiBounce.Get();
                if (ImGui::Checkbox("Multi-bounce AO##AO", &aoMultiBounce)) {
                    r_aoMultiBounce.Set(aoMultiBounce);
                }
                ImGui::SetItemTooltip("Approximates diffuse interreflection using material color. Applies to material AO even when GTAO is off. Changing this recompiles shaders.");

                const bool aoEnabled = aoMode != static_cast<int>(RenderAOMode::Off);
                const bool useGTAO = aoMode == static_cast<int>(RenderAOMode::GTAO);
                ImGui::BeginDisabled(!aoEnabled);
                bool aoHalfResolution = r_aoHalfResolution.Get();
                if (ImGui::Checkbox("Half resolution##AO", &aoHalfResolution)) {
                    r_aoHalfResolution.Set(aoHalfResolution);
                }
                bool aoTemporalNoise = r_aoTemporalNoise.Get();
                if (ImGui::Checkbox("Temporal noise##AO", &aoTemporalNoise)) {
                    r_aoTemporalNoise.Set(aoTemporalNoise);
                }
                ImGui::SetItemTooltip("Varies AO sampling each frame, even without TAA.");
                float aoRadius = r_aoRadius.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Radius##AO", &aoRadius, r_aoRadius.GetMinValue(), r_aoRadius.GetMaxValue(), "%.2f m", ImGuiSliderFlags_Logarithmic)) {
                    r_aoRadius.Set(aoRadius);
                }
                if (useGTAO) {
                    int gtaoQuality = r_gtaoQuality.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::Combo("Quality##GTAO", &gtaoQuality, "Low\0Medium\0High\0Ultra\0")) {
                        r_gtaoQuality.Set(gtaoQuality);
                    }

                    int gtaoDenoisePasses = r_gtaoDenoisePasses.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::SliderInt("Denoise passes##GTAO", &gtaoDenoisePasses, r_gtaoDenoisePasses.GetMinValue(), r_gtaoDenoisePasses.GetMaxValue())) {
                        r_gtaoDenoisePasses.Set(gtaoDenoisePasses);
                    }

                    bool gtao32BitDepth = r_gtao32BitDepth.Get();
                    if (ImGui::Checkbox("32-bit depth##GTAO", &gtao32BitDepth)) {
                        r_gtao32BitDepth.Set(gtao32BitDepth);
                    }

                    float gtaoPower = r_gtaoPower.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::SliderFloat("Power##GTAO", &gtaoPower, r_gtaoPower.GetMinValue(), r_gtaoPower.GetMaxValue(), "%.2f")) {
                        r_gtaoPower.Set(gtaoPower);
                    }

                    int gtaoDebug = r_gtaoDebug.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::Combo("Debug source##GTAO", &gtaoDebug, "Off\0Final AO\0Raw visibility\0Edges\0Depth mip 0\0Depth mip 1\0Depth mip 2\0Depth mip 3\0Depth mip 4\0")) {
                        r_gtaoDebug.Set(gtaoDebug);
                    }

                    float gtaoFalloffRange = r_gtaoFalloffRange.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::SliderFloat("Falloff range##GTAO", &gtaoFalloffRange, r_gtaoFalloffRange.GetMinValue(), r_gtaoFalloffRange.GetMaxValue(), "%.3f")) {
                        r_gtaoFalloffRange.Set(gtaoFalloffRange);
                    }

                    float gtaoRadiusMultiplier = r_gtaoRadiusMultiplier.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::SliderFloat("Radius multiplier##GTAO", &gtaoRadiusMultiplier, r_gtaoRadiusMultiplier.GetMinValue(), r_gtaoRadiusMultiplier.GetMaxValue(), "%.3f")) {
                        r_gtaoRadiusMultiplier.Set(gtaoRadiusMultiplier);
                    }

                    float gtaoSampleDistributionPower = r_gtaoSampleDistributionPower.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::SliderFloat("Sample distribution##GTAO", &gtaoSampleDistributionPower, r_gtaoSampleDistributionPower.GetMinValue(), r_gtaoSampleDistributionPower.GetMaxValue(), "%.2f")) {
                        r_gtaoSampleDistributionPower.Set(gtaoSampleDistributionPower);
                    }

                    float gtaoThinOccluderCompensation = r_gtaoThinOccluderCompensation.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::SliderFloat("Thin occluder compensation##GTAO", &gtaoThinOccluderCompensation, r_gtaoThinOccluderCompensation.GetMinValue(), r_gtaoThinOccluderCompensation.GetMaxValue(), "%.2f")) {
                        r_gtaoThinOccluderCompensation.Set(gtaoThinOccluderCompensation);
                    }

                    float gtaoDepthMipSamplingOffset = r_gtaoDepthMipSamplingOffset.Get();
                    ImGui::SetNextItemWidth(fontSize * 12.0f);
                    if (ImGui::SliderFloat("Depth mip offset##GTAO", &gtaoDepthMipSamplingOffset, r_gtaoDepthMipSamplingOffset.GetMinValue(), r_gtaoDepthMipSamplingOffset.GetMaxValue(), "%.2f")) {
                        r_gtaoDepthMipSamplingOffset.Set(gtaoDepthMipSamplingOffset);
                    }
                }
                ImGui::EndDisabled();
            }

            if (roundedCollapsingHeader("Shadows##ShadowsHeader")) {
                bool shadows = r_shadows2.Get();
                if (ImGui::Checkbox("Enabled##Shadows", &shadows)) {
                    r_shadows2.Set(shadows);
                }

                ImGui::SetNextItemWidth(fontSize * 12.0f);
                int shadowQuality = r_shadowMapQuality2.Get();
                if (ImGui::Combo("Shadow map quality##Shadows", &shadowQuality,
                    "1 comparison\0"
                    "5 comparisons\0"
                    "9 comparisons\0"
                    "16 Poisson comparisons\0")) {
                    r_shadowMapQuality2.Set(shadowQuality);
                }

                ImGui::BeginDisabled(shadowQuality != 3);
                bool shadowRotationUseTexture = r_shadowMapRotationUseTexture.Get();
                if (ImGui::Checkbox("Use STBN rotation##Shadows", &shadowRotationUseTexture)) {
                    r_shadowMapRotationUseTexture.Set(shadowRotationUseTexture);
                }
                ImGui::SetItemTooltip("Q3 Poisson rotation for CSM, point and spot shadows.\nChecked: STBN rotation. Unchecked: fixed-seed hash.\nSTBN changes each frame with TAA; otherwise the pattern stays fixed.\nSwitching recompiles shaders.");
                ImGui::EndDisabled();

                if (ImGui::BeginTabBar("ShadowTabs")) {
                    if (ImGui::BeginTabItem("Cascaded Shadow Map")) {
                        ImGui::BeginDisabled(shadowQuality != 3);
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        float filterRadius = r_csmFilterRadius.Get();
                        if (ImGui::SliderFloat("CSM Poisson filter radius", &filterRadius,
                            r_csmFilterRadius.GetMinValue(), r_csmFilterRadius.GetMaxValue(), "%.4f", ImGuiSliderFlags_AlwaysClamp)) {
                            r_csmFilterRadius.Set(filterRadius);
                        }
                        ImGui::SetItemTooltip("Q3 filter radius at 1024x1024. The effective texel radius scales with CSM resolution.");
                        ImGui::EndDisabled();

                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::BeginCombo("CSM resolution##Shadows", r_csmResolution.GetString())) {
                            static constexpr int resolutions[] = { 256, 512, 1024, 2048, 4096 };
                            const int currentResolution = r_csmResolution.Get();
                            for (int resolution : resolutions) {
                                const bool selected = resolution == currentResolution;
                                if (ImGui::Selectable(BE1::va("%d", resolution), selected)) {
                                    r_csmResolution.Set(resolution);
                                }
                                if (selected) {
                                    ImGui::SetItemDefaultFocus();
                                }
                            }
                            ImGui::EndCombo();
                        }

                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        int cascadeCount = r_csmCount.Get();
                        if (ImGui::SliderInt("CSM cascade count##Shadows", &cascadeCount,
                            r_csmCount.GetMinValue(), r_csmCount.GetMaxValue(), "%d", ImGuiSliderFlags_AlwaysClamp)) {
                            r_csmCount.Set(cascadeCount);
                        }

                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        float distance = r_csmMaxDistance.Get();
                        if (ImGui::DragFloat("CSM max distance##Shadows", &distance, 1.0f, 0.0f, 1000000.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp)) {
                            r_csmMaxDistance.Set(distance);
                        }

                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        float distributionExponent = r_csmDistributionExponent.Get();
                        if (ImGui::SliderFloat("CSM distribution exponent##Shadows", &distributionExponent, 1.0f, 4.0f, "%.2f")) {
                            r_csmDistributionExponent.Set(distributionExponent);
                        }
                        ImGui::SetItemTooltip("Ratio of successive cascade lengths. 1 gives uniform splits, 3 gives 1:3:9:27 for four cascades.");

                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        float blendFraction = r_csmBlendFraction.Get();
                        if (ImGui::SliderFloat("CSM blend fraction##Shadows", &blendFraction,
                            r_csmBlendFraction.GetMinValue(), r_csmBlendFraction.GetMaxValue(), "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
                            r_csmBlendFraction.Set(blendFraction);
                        }

                        const bool canDitherCSM = shadows && distance > 0.0f && cascadeCount > 1 && blendFraction > 0.0f;
                        ImGui::BeginDisabled(!canDitherCSM);
                        bool ditheredTransition = r_csmDitheredTransition.Get();
                        if (ImGui::Checkbox("Dithered CSM transition##Shadows", &ditheredTransition)) {
                            r_csmDitheredTransition.Set(ditheredTransition);
                        }
                        ImGui::SetItemTooltip("Use blue noise to sample one cascade per pixel or froxel in the blend region.\n"
                            "Opaque surfaces and the ocean change patterns with TAA. Transparent surfaces always use STBN slice 0.\n"
                            "Volumetric fog changes patterns only when its own history is valid.");
                        ImGui::EndDisabled();

                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        float fadeFraction = r_csmFadeFraction.Get();
                        if (ImGui::SliderFloat("CSM distance fade fraction", &fadeFraction, 0.01f, 1.0f, "%.2f")) {
                            r_csmFadeFraction.Set(fadeFraction);
                        }

                        if (ImGui::TreeNode("CSM depth bias")) {
                            static constexpr BE1::TCVar<float> *constantBiasCvars[RenderFrameSettings::CSMCascadeMaxCount] = {
                                &r_csmConstantDepthBias0,
                                &r_csmConstantDepthBias1,
                                &r_csmConstantDepthBias2,
                                &r_csmConstantDepthBias3
                            };
                            static constexpr BE1::TCVar<float> *slopeBiasCvars[RenderFrameSettings::CSMCascadeMaxCount] = {
                                &r_csmSlopeScaledDepthBias0,
                                &r_csmSlopeScaledDepthBias1,
                                &r_csmSlopeScaledDepthBias2,
                                &r_csmSlopeScaledDepthBias3
                            };

                            const ImGuiTableFlags tableFlags = ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV;
                            if (ImGui::BeginTable("CSMDepthBiasTable", 3, tableFlags)) {
                                ImGui::TableSetupColumn("Cascade", ImGuiTableColumnFlags_WidthFixed, fontSize * 5.0f);
                                ImGui::TableSetupColumn("Constant", ImGuiTableColumnFlags_WidthFixed, fontSize * 8.0f);
                                ImGui::TableSetupColumn("Slope-scaled", ImGuiTableColumnFlags_WidthFixed, fontSize * 9.0f);
                                ImGui::TableHeadersRow();

                                for (int cascadeIndex = 0; cascadeIndex < static_cast<int>(RenderFrameSettings::CSMCascadeMaxCount); ++cascadeIndex) {
                                    ImGui::PushID(cascadeIndex);
                                    ImGui::TableNextRow();
                                    ImGui::TableSetColumnIndex(0);
                                    ImGui::AlignTextToFramePadding();
                                    ImGui::Text("%d", cascadeIndex);

                                    ImGui::TableSetColumnIndex(1);
                                    ImGui::SetNextItemWidth(fontSize * 8.0f);
                                    float constantBias = constantBiasCvars[cascadeIndex]->Get();
                                    if (ImGui::DragFloat("##ConstantDepthBias", &constantBias, 1.0f, 0.0f, 0.0f, "%.0f")) {
                                        constantBiasCvars[cascadeIndex]->Set(constantBias);
                                    }
                                    ImGui::SetItemTooltip("r_csmConstantDepthBias%d\nCtrl+click to enter a value. D16 depth units, rounded to an integer.", cascadeIndex);

                                    ImGui::TableSetColumnIndex(2);
                                    ImGui::SetNextItemWidth(fontSize * 9.0f);
                                    float slopeBias = slopeBiasCvars[cascadeIndex]->Get();
                                    if (ImGui::DragFloat("##SlopeScaledDepthBias", &slopeBias, 0.05f, 0.0f, 0.0f, "%.2f")) {
                                        slopeBiasCvars[cascadeIndex]->Set(slopeBias);
                                    }
                                    ImGui::SetItemTooltip("r_csmSlopeScaledDepthBias%d\nCtrl+click to enter a value.", cascadeIndex);

                                    ImGui::PopID();
                                }
                                ImGui::EndTable();
                            }
                            ImGui::TreePop();
                        }

                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        int debugMode = r_shadowDebug.Get();
                        if (ImGui::Combo("Debug view##Shadows", &debugMode, "Off\0Visibility\0Coverage\0")) {
                            r_shadowDebug.Set(debugMode);
                        }
                        ImGui::SetItemTooltip("Visibility: black = shadow, white = lit.\nCoverage: cascade 0 = cyan, 1 = green, 2 = yellow, 3 = violet; red = outside, gray = inactive.");

                        ImGui::SeparatorText("Shadow map depth");
                        const RHI::Texture *shadowTexture = mainRenderContext->GetCSMDepthTexture();
                        static int selectedCascade = 0;
                        const int previewCascadeCount = r_csmCount.Get();
                        selectedCascade = BE1::Clamp(selectedCascade, 0, previewCascadeCount - 1);

                        if (previewCascadeCount > 1) {
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            ImGui::SliderInt("Cascade##ShadowMapDepth", &selectedCascade, 0, previewCascadeCount - 1);
                        }

                        if (!DrawImGuiTexturePreview(shadowTexture, mainRenderContext->GetCSMDepthSRV(), fontSize * 24.0f, true, static_cast<uint32_t>(selectedCascade))) {
                            ImGui::TextDisabled("Shadow map is unavailable.");
                        }

                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Shadow Atlas")) {
                        ImGui::BeginDisabled(shadowQuality != 3);
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        float localFilterRadius = r_shadowMapFilterRadius.Get();
                        if (ImGui::SliderFloat("Poisson filter radius", &localFilterRadius,
                            r_shadowMapFilterRadius.GetMinValue(), r_shadowMapFilterRadius.GetMaxValue(), "%.3f texels", ImGuiSliderFlags_AlwaysClamp)) {
                            r_shadowMapFilterRadius.Set(localFilterRadius);
                        }
                        ImGui::SetItemTooltip("r_shadowMapFilterRadius\nPoint/Spot Q3 maximum sample radius in texels at 1024 resolution. Scales with usable tile resolution.\nA wider spot cone produces a wider world-space filter at the same depth.");
                        ImGui::EndDisabled();

                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::BeginCombo("Atlas size##ShadowAtlas", r_shadowAtlasSize.GetString())) {
                            static constexpr int atlasSizes[] = { 1024, 2048, 4096, 8192 };
                            const int currentSize = r_shadowAtlasSize.Get();
                            for (int atlasSize : atlasSizes) {
                                const bool selected = atlasSize == currentSize;
                                if (ImGui::Selectable(BE1::va("%d", atlasSize), selected)) {
                                    r_shadowAtlasSize.Set(atlasSize);
                                }
                                if (selected) {
                                    ImGui::SetItemDefaultFocus();
                                }
                            }
                            ImGui::EndCombo();
                        }
                        ImGui::SetItemTooltip("r_shadowAtlasSize\nAtlas side length in texels. Uses power-of-two sizes; other values are rounded down.");

                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::BeginCombo("Max tile resolution##ShadowAtlas", r_shadowAtlasMaxTileResolution.GetString())) {
                            static constexpr int tileResolutions[] = { 64, 128, 256, 512, 1024, 2048 };
                            const int currentResolution = r_shadowAtlasMaxTileResolution.Get();
                            for (int tileResolution : tileResolutions) {
                                const bool selected = tileResolution == currentResolution;
                                if (ImGui::Selectable(BE1::va("%d", tileResolution), selected)) {
                                    r_shadowAtlasMaxTileResolution.Set(tileResolution);
                                }
                                if (selected) {
                                    ImGui::SetItemDefaultFocus();
                                }
                            }
                            ImGui::EndCombo();
                        }
                        ImGui::SetItemTooltip("r_shadowAtlasMaxTileResolution\nMaximum tile resolution including border. Applies per face for Point lights. Limited by atlas size; non-power-of-two values are rounded down.");

                        int maxShadowViews = r_shadowAtlasMaxViews.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderInt("Max shadow views##ShadowAtlas", &maxShadowViews,
                            r_shadowAtlasMaxViews.GetMinValue(), r_shadowAtlasMaxViews.GetMaxValue(), "%d", ImGuiSliderFlags_AlwaysClamp)) {
                            r_shadowAtlasMaxViews.Set(maxShadowViews);
                        }
                        ImGui::SetItemTooltip("r_shadowAtlasMaxViews\nMaximum shadow views per camera. Spot uses 1 view, Point uses 6. 0 disables local shadows. Ctrl+click to enter a value.");

                        float projectedSizeScaleSpot = r_shadowMapProjectedSizeScaleSpot.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Spot projected size scale##ShadowAtlas", &projectedSizeScaleSpot,
                            r_shadowMapProjectedSizeScaleSpot.GetMinValue(), r_shadowMapProjectedSizeScaleSpot.GetMaxValue(), "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
                            r_shadowMapProjectedSizeScaleSpot.Set(projectedSizeScaleSpot);
                        }
                        ImGui::SetItemTooltip("r_shadowMapProjectedSizeScaleSpot\nScales projected light size when selecting Spot shadow resolution. Higher values request higher resolutions.");

                        float projectedSizeScalePoint = r_shadowMapProjectedSizeScalePoint.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Point projected size scale##ShadowAtlas", &projectedSizeScalePoint,
                            r_shadowMapProjectedSizeScalePoint.GetMinValue(), r_shadowMapProjectedSizeScalePoint.GetMaxValue(), "%.3f", ImGuiSliderFlags_AlwaysClamp)) {
                            r_shadowMapProjectedSizeScalePoint.Set(projectedSizeScalePoint);
                        }
                        ImGui::SetItemTooltip("r_shadowMapProjectedSizeScalePoint\nScales projected light size when selecting Point shadow resolution. Higher values request higher resolutions.");

                        bool shadowLoadBalancing = r_shadowAtlasLoadBalancing.Get();
                        if (ImGui::Checkbox("Load balancing##ShadowAtlas", &shadowLoadBalancing)) {
                            r_shadowAtlasLoadBalancing.Set(shadowLoadBalancing);
                        }
                        ImGui::SetItemTooltip("r_shadowAtlasLoadBalancing\nEach halving of projected size below the every-frame threshold doubles the update interval, up to %u frames. Previous depth is reused in between. Shadows without valid depth always update. Point light faces update together.", RenderFrameSettings::ShadowAtlasMaxUpdateInterval);

                        ImGui::BeginDisabled(!shadowLoadBalancing);
                        int updateMinProjectedSize = r_shadowMapUpdateMinProjectedSize.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderInt("Every-frame size##ShadowAtlas", &updateMinProjectedSize,
                            r_shadowMapUpdateMinProjectedSize.GetMinValue(), r_shadowMapUpdateMinProjectedSize.GetMaxValue(), "%d px", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) {
                            r_shadowMapUpdateMinProjectedSize.Set(updateMinProjectedSize);
                        }
                        ImGui::SetItemTooltip("r_shadowMapUpdateMinProjectedSize\nPoint/Spot lights at or above this projected size update their shadows every frame. Each halving of size doubles the update interval, up to %u frames.\nUses the longer edge in render-resolution pixels, before projected size scaling. Ctrl+click to enter a value.", RenderFrameSettings::ShadowAtlasMaxUpdateInterval);
                        ImGui::EndDisabled();

                        BuildImGuiShadowAtlasPreview();

                        ImGui::EndTabItem();
                    }

                    ImGui::EndTabBar();
                }
            }

            if (roundedCollapsingHeader("Screen Space Reflection##SSRHeader")) {
                bool ssr = r_ssr.Get();
                if (ImGui::Checkbox("Screen-space reflections", &ssr)) {
                    r_ssr.Set(ssr);
                }

                ImGui::BeginDisabled(!ssr);

                int ssrResolutionMode = r_ssrResolutionMode.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::Combo("Resolution##SSR", &ssrResolutionMode, "Full\0Half (1/2)\0Quarter (1/4)\0")) {
                    r_ssrResolutionMode.Set(ssrResolutionMode);
                }
                ImGui::SetItemTooltip("Resolution scale per axis, shared by opaque and transparent reflections.");

                bool ssrTransparent = r_ssrTransparent.Get();
                if (ImGui::Checkbox("Transparent surfaces", &ssrTransparent)) {
                    r_ssrTransparent.Set(ssrTransparent);
                }

                int ssrDebug = r_ssrDebug.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::Combo("Debug output##SSR", &ssrDebug, "Off\0Raw reflection\0Upsampled reflection\0Trace status\0History UV\0Confidence\0Iterations\0")) {
                    r_ssrDebug.Set(ssrDebug);
                }

                ImGui::BeginDisabled(ssrDebug == SSRDebugMode::Off || !ssrTransparent);
                bool ssrDebugTransparent = r_ssrDebugTransparent.Get();
                if (ImGui::Checkbox("Debug transparent SSR", &ssrDebugTransparent)) {
                    r_ssrDebugTransparent.Set(ssrDebugTransparent);
                }
                ImGui::EndDisabled();

                int ssrTraceMaxIterations = r_ssrTraceMaxIterations.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderInt("Trace max iterations", &ssrTraceMaxIterations, r_ssrTraceMaxIterations.GetMinValue(), r_ssrTraceMaxIterations.GetMaxValue())) {
                    r_ssrTraceMaxIterations.Set(ssrTraceMaxIterations);
                }

                float ssrTraceThickness = r_ssrTraceThickness.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Trace thickness", &ssrTraceThickness, r_ssrTraceThickness.GetMinValue(), r_ssrTraceThickness.GetMaxValue(), "%.2f m")) {
                    r_ssrTraceThickness.Set(ssrTraceThickness);
                }

                float ssrRayRoughnessScale = r_ssrRayRoughnessScale.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Ray roughness scale", &ssrRayRoughnessScale,
                    r_ssrRayRoughnessScale.GetMinValue(), r_ssrRayRoughnessScale.GetMaxValue(), "%.2f")) {
                    r_ssrRayRoughnessScale.Set(ssrRayRoughnessScale);
                }
                ImGui::SetItemTooltip("Distributes GGX roughness between stochastic ray directions and cone filtering. 0 uses mirror rays; 0.71 is an even split.");

                float ssrScreenEdgeFade = r_ssrScreenEdgeFade.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Screen-edge fade", &ssrScreenEdgeFade, r_ssrScreenEdgeFade.GetMinValue(), r_ssrScreenEdgeFade.GetMaxValue(), "%.3f")) {
                    r_ssrScreenEdgeFade.Set(ssrScreenEdgeFade);
                }

                float ssrRoughnessFadeStart = r_ssrRoughnessFadeStart.Get();
                float ssrRoughnessFadeEnd = r_ssrRoughnessFadeEnd.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Roughness fade start", &ssrRoughnessFadeStart, r_ssrRoughnessFadeStart.GetMinValue(), ssrRoughnessFadeEnd, "%.2f")) {
                    r_ssrRoughnessFadeStart.Set(ssrRoughnessFadeStart);
                }

                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Roughness fade end", &ssrRoughnessFadeEnd, r_ssrRoughnessFadeEnd.GetMinValue(), r_ssrRoughnessFadeEnd.GetMaxValue(), "%.2f")) {
                    r_ssrRoughnessFadeEnd.Set(ssrRoughnessFadeEnd);
                    if (r_ssrRoughnessFadeStart.Get() > ssrRoughnessFadeEnd) {
                        r_ssrRoughnessFadeStart.Set(ssrRoughnessFadeEnd);
                    }
                }

                bool ssrTemporal = r_ssrTemporal.Get();
                if (ImGui::Checkbox("Temporal accumulation##SSR", &ssrTemporal)) {
                    r_ssrTemporal.Set(ssrTemporal);
                }

                ImGui::BeginDisabled(!ssrTemporal);
                float ssrTemporalHistoryWeight = r_ssrTemporalHistoryWeight.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Temporal history weight", &ssrTemporalHistoryWeight, r_ssrTemporalHistoryWeight.GetMinValue(), r_ssrTemporalHistoryWeight.GetMaxValue(), "%.2f")) {
                    r_ssrTemporalHistoryWeight.Set(ssrTemporalHistoryWeight);
                }
                ImGui::EndDisabled();

                ImGui::EndDisabled();
            }

            if (roundedCollapsingHeader("Fog##VolumetricFogHeader")) {
                ImGui::PushID("VolumetricFog");
                float fogAnisotropy = r_fogAnisotropy.Get();
                ImGui::SetNextItemWidth(fontSize * 12.0f);
                if (ImGui::SliderFloat("Anisotropy (g)", &fogAnisotropy,
                    r_fogAnisotropy.GetMinValue(), r_fogAnisotropy.GetMaxValue(), "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
                    r_fogAnisotropy.Set(fogAnisotropy);
                }
                ImGui::SetItemTooltip("Shared by height fog and all local fog volumes, including analytic height fog. 0 is isotropic; positive values favor forward scattering when looking toward a light.");

                bool vfogEnabled = r_vfog.Get();
                if (ImGui::Checkbox("Volumetric fog", &vfogEnabled)) {
                    r_vfog.Set(vfogEnabled);
                }
                ImGui::SetItemTooltip("Render fog media with froxel volumes. Height fog remains analytic when disabled.");

                ImGui::BeginDisabled(!vfogEnabled);
                ImGui::PushItemWidth(fontSize * 12.0f);

                int vfogTileBaseSize = r_vfogTileBaseSize.Get();
                if (ImGui::SliderInt("Tile base size", &vfogTileBaseSize,
                    r_vfogTileBaseSize.GetMinValue(), r_vfogTileBaseSize.GetMaxValue(), "%d", ImGuiSliderFlags_AlwaysClamp)) {
                    r_vfogTileBaseSize.Set(vfogTileBaseSize);
                }
                ImGui::SetItemTooltip("Tile count per axis for a square viewport. XY counts follow the viewport aspect ratio while their product stays near this value squared, independent of render resolution. Larger values improve detail and increase GPU cost.");

                int vfogSliceCount = r_vfogSliceCount.Get();
                if (ImGui::SliderInt("Slice count", &vfogSliceCount,
                    r_vfogSliceCount.GetMinValue(), r_vfogSliceCount.GetMaxValue(), "%d", ImGuiSliderFlags_AlwaysClamp)) {
                    r_vfogSliceCount.Set(vfogSliceCount);
                    if (r_vfogDebugSlice.Get() >= vfogSliceCount) {
                        r_vfogDebugSlice.Set(vfogSliceCount - 1);
                    }
                }

                float vfogFarDepth = r_vfogFarDepth.Get();
                if (ImGui::DragFloat("Far depth", &vfogFarDepth, 0.1f,
                    r_vfogFarDepth.GetMinValue(), r_vfogFarDepth.GetMaxValue(), "%.2f m", ImGuiSliderFlags_AlwaysClamp)) {
                    r_vfogFarDepth.Set(vfogFarDepth);
                }
                ImGui::SetItemTooltip("Positive view-space end depth for the froxel volume, limited by the camera's far plane. The volume is disabled when this is not beyond the fog near depth.");

                float vfogDepthScale = r_vfogDepthDistributionScale.Get();
                if (ImGui::SliderFloat("Depth distribution scale", &vfogDepthScale,
                    r_vfogDepthDistributionScale.GetMinValue(), r_vfogDepthDistributionScale.GetMaxValue(), "%.2f m", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) {
                    r_vfogDepthDistributionScale.Set(vfogDepthScale);
                }
                ImGui::SetItemTooltip("Smaller values concentrate depth slices near the camera. Larger values approach uniform spacing.");

                ImGui::Separator();

                bool vfogLocalVolumeFroxelCulling = r_vfogLocalVolumeFroxelCulling.Get();
                if (ImGui::Checkbox("Local fog volume froxel culling", &vfogLocalVolumeFroxelCulling)) {
                    r_vfogLocalVolumeFroxelCulling.Set(vfogLocalVolumeFroxelCulling);
                }
                ImGui::SetItemTooltip("Skip local fog volumes that do not overlap the current fog cell.");

                bool vfogShadows = r_vfogShadows.Get();
                if (ImGui::Checkbox("Shadows", &vfogShadows)) {
                    r_vfogShadows.Set(vfogShadows);
                }
                ImGui::SetItemTooltip("Apply shadow visibility to fog lighting.");

                float vfogLightDistanceBiasScale = r_vfogLightDistanceBiasScale.Get();
                if (ImGui::SliderFloat("Light distance bias scale", &vfogLightDistanceBiasScale,
                    r_vfogLightDistanceBiasScale.GetMinValue(), r_vfogLightDistanceBiasScale.GetMaxValue(), "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
                    r_vfogLightDistanceBiasScale.Set(vfogLightDistanceBiasScale);
                }
                ImGui::SetItemTooltip("Soften point and spot light peaks in fog according to cell size. Higher values reduce flicker but dim the light center. Zero disables the bias.");

                bool vfogJitter = r_vfogJitter.Get();
                if (ImGui::Checkbox("STBN jitter", &vfogJitter)) {
                    r_vfogJitter.Set(vfogJitter);
                }
                ImGui::SetItemTooltip("Vary lighting sample positions within fog cells using STBN XYZ noise. The pattern advances with temporal accumulation; otherwise it stays fixed. Disable to sample cell centers.");

                bool vfogTemporal = r_vfogTemporal.Get();
                if (ImGui::Checkbox("Temporal accumulation", &vfogTemporal)) {
                    r_vfogTemporal.Set(vfogTemporal);
                }
                ImGui::SetItemTooltip("Accumulate reprojected fog lighting. STBN jitter advances each frame when enabled and history weight is above zero.");

                ImGui::BeginDisabled(!vfogTemporal);
                float vfogHistoryWeight = r_vfogTemporalHistoryWeight.Get();
                if (ImGui::SliderFloat("History weight", &vfogHistoryWeight,
                    r_vfogTemporalHistoryWeight.GetMinValue(), r_vfogTemporalHistoryWeight.GetMaxValue(), "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
                    r_vfogTemporalHistoryWeight.Set(vfogHistoryWeight);
                }
                ImGui::SetItemTooltip("Higher values smooth more but respond more slowly to lighting changes.");
                ImGui::EndDisabled();

                ImGui::Separator();

                int vfogDebug = r_vfogDebug.Get();
                if (ImGui::Combo("Debug output", &vfogDebug,
                    "Composite\0Optical depth\0Depth slices\0Extinction\0Scattering + emission source\0Accumulated radiance\0Transmittance\0")) {
                    r_vfogDebug.Set(vfogDebug);
                }
                if (vfogDebug == 1) {
                    ImGui::SetItemTooltip("Optical depth = -ln(T) includes fog and aerial perspective up to the opaque surface, each within its own range.\nSky includes fog only.");
                    ImGui::TextDisabled("Optical depth: 0 (blue) - 3+ (red)");
                }

                const bool vfogDebugUsesSlice = vfogDebug >= 3 && vfogDebug <= 6;
                ImGui::BeginDisabled(!vfogDebugUsesSlice);
                int vfogDebugSlice = BE1::Clamp(r_vfogDebugSlice.Get(), 0, vfogSliceCount - 1);
                if (ImGui::SliderInt("Debug slice", &vfogDebugSlice, 0, vfogSliceCount - 1, "%d", ImGuiSliderFlags_AlwaysClamp)) {
                    r_vfogDebugSlice.Set(vfogDebugSlice);
                }
                ImGui::EndDisabled();

                ImGui::PopItemWidth();
                ImGui::EndDisabled();
                ImGui::PopID();
            }

            if (roundedCollapsingHeader("Post Process##RenderPostProcessHeader")) {
                bool postProcessing = !r_skipPostProcess.Get();
                if (ImGui::Checkbox("Post processing", &postProcessing)) {
                    r_skipPostProcess.Set(!postProcessing);
                }

                if (ImGui::BeginTabBar("PostProcessTabs")) {
                    if (ImGui::BeginTabItem("Bloom")) {
                        int bloomMode = r_bloom.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::Combo("Bloom", &bloomMode,
                            "Off\0"
                            "Pyramid\0"
                            "Convolution\0")) {
                            r_bloom.Set(bloomMode);
                        }
                        const bool useBloom = bloomMode != static_cast<int>(RenderBloomMode::Off);
                        const bool usePyramidBloom = bloomMode == static_cast<int>(RenderBloomMode::Pyramid);
                        const bool useConvolutionBloom = bloomMode == static_cast<int>(RenderBloomMode::Convolution);

                        if (useBloom) {
                            float bloomThreshold = r_bloomThreshold.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom threshold", &bloomThreshold, r_bloomThreshold.GetMinValue(), r_bloomThreshold.GetMaxValue(), "%.2f")) {
                                r_bloomThreshold.Set(bloomThreshold);
                            }

                            float bloomIntensity = r_bloomIntensity.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom intensity", &bloomIntensity, r_bloomIntensity.GetMinValue(), r_bloomIntensity.GetMaxValue(), "%.3f")) {
                                r_bloomIntensity.Set(bloomIntensity);
                            }

                            float bloomDirtIntensity = r_bloomDirtIntensity.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom dirt intensity", &bloomDirtIntensity,
                                r_bloomDirtIntensity.GetMinValue(), r_bloomDirtIntensity.GetMaxValue(), "%.3f")) {
                                r_bloomDirtIntensity.Set(bloomDirtIntensity);
                            }
                        }

                        if (usePyramidBloom) {
                            int pyramidBloomPrefilterQuality = r_pyramidBloomPrefilterQuality.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::Combo("Bloom prefilter quality", &pyramidBloomPrefilterQuality,
                                "Rotated Grid 5 Tap\0"
                                "Jimenez 13 Tap\0")) {
                                r_pyramidBloomPrefilterQuality.Set(pyramidBloomPrefilterQuality);
                            }

                            int pyramidBloomMipCount = r_pyramidBloomMipCount.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderInt("Bloom mip count", &pyramidBloomMipCount,
                                r_pyramidBloomMipCount.GetMinValue(), r_pyramidBloomMipCount.GetMaxValue(), "%d", ImGuiSliderFlags_AlwaysClamp)) {
                                r_pyramidBloomMipCount.Set(pyramidBloomMipCount);
                            }

                            float pyramidBloomScatter = r_pyramidBloomScatter.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom scatter", &pyramidBloomScatter, r_pyramidBloomScatter.GetMinValue(), r_pyramidBloomScatter.GetMaxValue(), "%.3f")) {
                                r_pyramidBloomScatter.Set(pyramidBloomScatter);
                            }

                            float pyramidBloomPrefilterRadius = r_pyramidBloomPrefilterRadius.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom prefilter radius", &pyramidBloomPrefilterRadius, r_pyramidBloomPrefilterRadius.GetMinValue(), r_pyramidBloomPrefilterRadius.GetMaxValue(), "%.2f")) {
                                r_pyramidBloomPrefilterRadius.Set(pyramidBloomPrefilterRadius);
                            }

                            float pyramidBloomDownsampleRadius = r_pyramidBloomDownsampleRadius.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom downsample radius", &pyramidBloomDownsampleRadius, r_pyramidBloomDownsampleRadius.GetMinValue(), r_pyramidBloomDownsampleRadius.GetMaxValue(), "%.2f")) {
                                r_pyramidBloomDownsampleRadius.Set(pyramidBloomDownsampleRadius);
                            }

                            float pyramidBloomUpsampleRadius = r_pyramidBloomUpsampleRadius.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom upsample radius", &pyramidBloomUpsampleRadius, r_pyramidBloomUpsampleRadius.GetMinValue(), r_pyramidBloomUpsampleRadius.GetMaxValue(), "%.2f")) {
                                r_pyramidBloomUpsampleRadius.Set(pyramidBloomUpsampleRadius);
                            }
                        }

                        if (useConvolutionBloom) {
                            static constexpr int convolutionBloomFFTMaxSizeOptions[] = { 256, 512, 1024 };
                            int convolutionBloomFFTMaxSize = r_convolutionBloomFFTMaxSize.Get();
                            int convolutionBloomFFTMaxSizeIndex = convolutionBloomFFTMaxSize <= 256 ? 0 : (convolutionBloomFFTMaxSize <= 512 ? 1 : 2);
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::Combo("Bloom FFT max size", &convolutionBloomFFTMaxSizeIndex,
                                "256\0"
                                "512\0"
                                "1024\0")) {
                                r_convolutionBloomFFTMaxSize.Set(convolutionBloomFFTMaxSizeOptions[convolutionBloomFFTMaxSizeIndex]);
                            }

                            float convolutionBloomPrefilterRadius = r_convolutionBloomPrefilterRadius.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom prefilter radius", &convolutionBloomPrefilterRadius, r_convolutionBloomPrefilterRadius.GetMinValue(), r_convolutionBloomPrefilterRadius.GetMaxValue(), "%.2f")) {
                                r_convolutionBloomPrefilterRadius.Set(convolutionBloomPrefilterRadius);
                            }

                            int convolutionBloomKernelSource = app_convolutionBloomKernelSource.Get();
                            const char *currentKernelSourceName = convolutionBloomKernelSource == static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture) ? "From Aperture" : "Preset";
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::BeginCombo("Bloom kernel source", currentKernelSourceName)) {
                                const bool presetSelected = convolutionBloomKernelSource == static_cast<int>(App::ConvolutionBloomKernelSource::Preset);
                                if (ImGui::Selectable("Preset", presetSelected)) {
                                    if (!presetSelected) {
                                        app_convolutionBloomKernelSource.Set(static_cast<int>(App::ConvolutionBloomKernelSource::Preset));
                                        convolutionBloomKernelSource = static_cast<int>(App::ConvolutionBloomKernelSource::Preset);
                                    }
                                }
                                if (presetSelected) {
                                    ImGui::SetItemDefaultFocus();
                                }

                                if (ImGui::Selectable("From Aperture", convolutionBloomKernelSource == static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture))) {
                                    if (convolutionBloomKernelSource != static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture)) {
                                        app_convolutionBloomKernelSource.Set(static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture));
                                        convolutionBloomKernelSource = static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture);
                                    }
                                }
                                if (convolutionBloomKernelSource == static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture)) {
                                    ImGui::SetItemDefaultFocus();
                                }
                                ImGui::EndCombo();
                            }

                            if (convolutionBloomKernelSource == static_cast<int>(App::ConvolutionBloomKernelSource::Preset)) {
                                char currentKernelName[32];
                                GetConvolutionBloomKernelPresetName(app_convolutionBloomKernelPreset.Get(), currentKernelName, sizeof(currentKernelName));
                                ImGui::SetNextItemWidth(fontSize * 12.0f);
                                if (ImGui::BeginCombo("Bloom kernel preset", currentKernelName)) {
                                    for (int kernelPreset = 0; kernelPreset < App::ConvolutionBloomKernelPresetCount; ++kernelPreset) {
                                        char kernelName[32];
                                        GetConvolutionBloomKernelPresetName(kernelPreset, kernelName, sizeof(kernelName));

                                        const bool isSelected = kernelPreset == app_convolutionBloomKernelPreset.Get();
                                        if (ImGui::Selectable(kernelName, isSelected)) {
                                            if (kernelPreset != app_convolutionBloomKernelPreset.Get()) {
                                                app_convolutionBloomKernelPreset.Set(kernelPreset);
                                            }
                                        }
                                        if (isSelected) {
                                            ImGui::SetItemDefaultFocus();
                                        }
                                    }
                                    ImGui::EndCombo();
                                }
                            } else if (convolutionBloomKernelSource == static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture)) {
                                int convolutionBloomAperturePreset = app_convolutionBloomAperturePreset.Get();
                                ImGui::SetNextItemWidth(fontSize * 12.0f);
                                if (ImGui::Combo("Bloom aperture preset", &convolutionBloomAperturePreset,
                                    "Triangle\0"
                                    "Square\0"
                                    "Horz Rectangle\0"
                                    "Vert Rectangle\0"
                                    "Double Slit\0"
                                    "Pentagon\0"
                                    "Hexagon\0"
                                    "Heptagon\0"
                                    "Octagon\0"
                                    "Circle 1\0"
                                    "Circle 2\0"
                                    "Pupil\0"
                                    "Pupil 2\0")) {
                                    app_convolutionBloomAperturePreset.Set(convolutionBloomAperturePreset);
                                }

                                if (convolutionBloomApertureTexture && convolutionBloomApertureTexture->IsReadyForRendering()) {
                                    const RHI::Texture *apertureTexture = convolutionBloomApertureTexture->GetRHITexture();
                                    if (apertureTexture) {
                                        ImGui::Spacing();
                                        DrawImGuiTexturePreview(apertureTexture, RHI::ViewID::PrimaryID, fontSize * 8.0f, false);
                                    }
                                }
                            }

                            float convolutionBloomKernelRotation = r_convolutionBloomKernelRotation.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom kernel rotation", &convolutionBloomKernelRotation, -180.0f, 180.0f, "%.1f deg")) {
                                r_convolutionBloomKernelRotation.Set(convolutionBloomKernelRotation);
                            }

                            float convolutionBloomKernelScale = r_convolutionBloomKernelScale.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom kernel scale", &convolutionBloomKernelScale, r_convolutionBloomKernelScale.GetMinValue(), r_convolutionBloomKernelScale.GetMaxValue(), "%.3f")) {
                                r_convolutionBloomKernelScale.Set(convolutionBloomKernelScale);
                            }

                            float convolutionBloomKernelGain = r_convolutionBloomKernelGain.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom kernel gain", &convolutionBloomKernelGain, r_convolutionBloomKernelGain.GetMinValue(), r_convolutionBloomKernelGain.GetMaxValue(), "%.4f")) {
                                r_convolutionBloomKernelGain.Set(convolutionBloomKernelGain);
                            }

                            float convolutionBloomPaddingTrim = r_convolutionBloomPaddingTrim.Get();
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::SliderFloat("Bloom padding trim", &convolutionBloomPaddingTrim, r_convolutionBloomPaddingTrim.GetMinValue(), r_convolutionBloomPaddingTrim.GetMaxValue(), "%.3f")) {
                                r_convolutionBloomPaddingTrim.Set(convolutionBloomPaddingTrim);
                            }

                            if (convolutionBloomKernelSource == static_cast<int>(App::ConvolutionBloomKernelSource::GenerateFromAperture)) {
                                bool regenerateConvolutionBloomKernel = false;

                                float convolutionBloomApertureScale = r_convolutionBloomApertureScale.Get();
                                ImGui::SetNextItemWidth(fontSize * 12.0f);
                                if (ImGui::SliderFloat("Bloom aperture scale", &convolutionBloomApertureScale, r_convolutionBloomApertureScale.GetMinValue(), r_convolutionBloomApertureScale.GetMaxValue(), "%.3f")) {
                                    r_convolutionBloomApertureScale.Set(convolutionBloomApertureScale);
                                }
                                regenerateConvolutionBloomKernel |= ImGui::IsItemDeactivatedAfterEdit();

                                float convolutionBloomDispersionAmount = r_convolutionBloomDispersionAmount.Get();
                                ImGui::SetNextItemWidth(fontSize * 12.0f);
                                if (ImGui::SliderFloat("Bloom dispersion amount", &convolutionBloomDispersionAmount, r_convolutionBloomDispersionAmount.GetMinValue(), r_convolutionBloomDispersionAmount.GetMaxValue(), "%.3f")) {
                                    r_convolutionBloomDispersionAmount.Set(convolutionBloomDispersionAmount);
                                }
                                regenerateConvolutionBloomKernel |= ImGui::IsItemDeactivatedAfterEdit();

                                if (regenerateConvolutionBloomKernel) {
                                    RegenerateConvolutionBloomKernel();
                                }
                            }
                        }

                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Tone Mapping")) {
                        bool toneMapping = r_toneMapping.Get();
                        if (ImGui::Checkbox("Tone mapping", &toneMapping)) {
                            r_toneMapping.Set(toneMapping);
                        }

                        if (mainRenderContext && mainRenderContext->GetDisplayOutputSettings().hdrOutputActive) {
                            const auto &outputSettings = mainRenderContext->GetDisplayOutputSettings();
                            ImGui::Text("HDR tone map operator: %s (auto)", outputSettings.hdrToneMappingOperator == ToneMappingOperator::GT7 ? "GT7" : "Filmic GT");
                            ImGui::SetItemTooltip("Uses Filmic GT below %g nits of output peak luminance, otherwise GT7.", GT7_SDR_PAPER_WHITE_NITS);
                        } else {
                            int toneMapOp = BE1::Clamp(r_toneMapOp.Get(), static_cast<int>(ToneMappingOperator::Linear), static_cast<int>(ToneMappingOperator::ACESFitted));
                            ImGui::SetNextItemWidth(fontSize * 12.0f);
                            if (ImGui::Combo("Tone map operator", &toneMapOp,
                                "Linear\0"
                                "Exponential\0"
                                "Logarithmic\0"
                                "Drago Logarithmic\0"
                                "Reinhard\0"
                                "Reinhard Extended\0"
                                "Filmic ALU\0"
                                "Filmic ACES\0"
                                "Filmic Unreal3\0"
                                "Filmic Uncharted 2\0"
                                "Filmic GT\0"
                                "GT7\0"
                                "PBR Neutral\0"
                                "AgX\0"
                                "AgXPunch\0"
                                "ACESFitted\0\0")) {
                                r_toneMapOp.Set(toneMapOp);
                            }
                        }

                        float luminanceLogMin = r_toneMapLuminanceLogMin.Get();
                        float luminanceLogMax = r_toneMapLuminanceLogMax.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::DragFloatRange2("Luminance log2 range", &luminanceLogMin, &luminanceLogMax, 0.05f, -16.0f, 16.0f, "Min: %.2f", "Max: %.2f")) {
                            r_toneMapLuminanceLogMin.Set(luminanceLogMin);
                            r_toneMapLuminanceLogMax.Set(BE1::Max(luminanceLogMax, luminanceLogMin + 0.0001f));
                        }

                        float luminanceAdaptationRate = r_toneMapLuminanceAdaptationRate.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Luminance adaptation rate", &luminanceAdaptationRate, r_toneMapLuminanceAdaptationRate.GetMinValue(), r_toneMapLuminanceAdaptationRate.GetMaxValue(), "%.2f")) {
                            r_toneMapLuminanceAdaptationRate.Set(luminanceAdaptationRate);
                        }

                        float middleGray = r_toneMapMiddleGray.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Middle gray", &middleGray, r_toneMapMiddleGray.GetMinValue(), r_toneMapMiddleGray.GetMaxValue(), "%.3f")) {
                            r_toneMapMiddleGray.Set(middleGray);
                        }

                        float exposureCompensation = r_toneMapExposureCompensation.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Exposure compensation", &exposureCompensation, r_toneMapExposureCompensation.GetMinValue(), r_toneMapExposureCompensation.GetMaxValue(), "%.2f EV")) {
                            r_toneMapExposureCompensation.Set(exposureCompensation);
                        }

                        float minExposureEV = r_toneMapMinExposureEV.Get();
                        float maxExposureEV = r_toneMapMaxExposureEV.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::DragFloatRange2("Auto exposure EV range", &minExposureEV, &maxExposureEV, 0.05f, r_toneMapMinExposureEV.GetMinValue(), r_toneMapMaxExposureEV.GetMaxValue(), "Min: %.2f EV", "Max: %.2f EV")) {
                            r_toneMapMinExposureEV.Set(minExposureEV);
                            r_toneMapMaxExposureEV.Set(BE1::Max(maxExposureEV, minExposureEV));
                        }

                        float whiteBalanceTemperature = r_whiteBalanceTemperature.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("White balance temperature", &whiteBalanceTemperature, r_whiteBalanceTemperature.GetMinValue(), r_whiteBalanceTemperature.GetMaxValue(), "%.0f K")) {
                            r_whiteBalanceTemperature.Set(whiteBalanceTemperature);
                        }

                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Color Grading")) {
                        bool colorGrading = r_colorGrading.Get();
                        if (ImGui::Checkbox("Color grading", &colorGrading)) {
                            r_colorGrading.Set(colorGrading);
                        }

                        bool colorGradingLUTChanged = false;

                        float colorGradingSaturation = r_colorGradingSaturation.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Color grading saturation", &colorGradingSaturation,
                            r_colorGradingSaturation.GetMinValue(), r_colorGradingSaturation.GetMaxValue(), "%.3f")) {
                            r_colorGradingSaturation.Set(colorGradingSaturation);
                            colorGradingLUTChanged = true;
                        }

                        float colorGradingContrast = r_colorGradingContrast.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Color grading contrast", &colorGradingContrast,
                            r_colorGradingContrast.GetMinValue(), r_colorGradingContrast.GetMaxValue(), "%.3f")) {
                            r_colorGradingContrast.Set(colorGradingContrast);
                            colorGradingLUTChanged = true;
                        }

                        float colorGradingGamma = r_colorGradingGamma.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Color grading gamma", &colorGradingGamma,
                            r_colorGradingGamma.GetMinValue(), r_colorGradingGamma.GetMaxValue(), "%.3f")) {
                            r_colorGradingGamma.Set(colorGradingGamma);
                            colorGradingLUTChanged = true;
                        }

                        float colorGradingGain = r_colorGradingGain.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Color grading gain", &colorGradingGain,
                            r_colorGradingGain.GetMinValue(), r_colorGradingGain.GetMaxValue(), "%.3f")) {
                            r_colorGradingGain.Set(colorGradingGain);
                            colorGradingLUTChanged = true;
                        }

                        float colorGradingTint[3] = {
                            r_colorGradingTintR.Get(),
                            r_colorGradingTintG.Get(),
                            r_colorGradingTintB.Get()
                        };
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::ColorEdit3("Color tint", colorGradingTint, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR)) {
                            colorGradingTint[0] = BE1::Clamp(colorGradingTint[0], r_colorGradingTintR.GetMinValue(), r_colorGradingTintR.GetMaxValue());
                            colorGradingTint[1] = BE1::Clamp(colorGradingTint[1], r_colorGradingTintG.GetMinValue(), r_colorGradingTintG.GetMaxValue());
                            colorGradingTint[2] = BE1::Clamp(colorGradingTint[2], r_colorGradingTintB.GetMinValue(), r_colorGradingTintB.GetMaxValue());
                            r_colorGradingTintR.Set(colorGradingTint[0]);
                            r_colorGradingTintG.Set(colorGradingTint[1]);
                            r_colorGradingTintB.Set(colorGradingTint[2]);
                            colorGradingLUTChanged = true;
                        }

                        if (colorGradingLUTChanged) {
                            renderSystem->RequestColorGradingLUTUpdate();
                        }

                        ImGui::EndTabItem();
                    }

                    if (ImGui::BeginTabItem("Image Effects")) {
                        float lensDistortion = r_lensDistortion.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Lens distortion", &lensDistortion, r_lensDistortion.GetMinValue(), r_lensDistortion.GetMaxValue(), "%.3f")) {
                            r_lensDistortion.Set(lensDistortion);
                        }

                        float chromaticAberration = r_chromaticAberration.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Chromatic aberration", &chromaticAberration, r_chromaticAberration.GetMinValue(), r_chromaticAberration.GetMaxValue(), "%.2f px")) {
                            r_chromaticAberration.Set(chromaticAberration);
                        }

                        float vignette = r_vignette.Get();
                        ImGui::SetNextItemWidth(fontSize * 12.0f);
                        if (ImGui::SliderFloat("Vignette", &vignette, r_vignette.GetMinValue(), r_vignette.GetMaxValue(), "%.3f")) {
                            r_vignette.Set(vignette);
                        }

                        bool dithering = r_dithering.Get();
                        if (ImGui::Checkbox("Dithering", &dithering)) {
                            r_dithering.Set(dithering);
                        }

                        ImGui::EndTabItem();
                    }

                    ImGui::EndTabBar();
                }
            }

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Physics")) {
            if (physicsWorld) {
                const float itemWidth = fontSize * 12.0f;

                bool simulationEnabled = BE1::cvarSystem.GetCVarBool("physics_enable");
                if (ImGui::Checkbox("Simulation", &simulationEnabled)) {
                    BE1::cvarSystem.SetCVarBool("physics_enable", simulationEnabled);
                }

                BE1::Vec3 gravity = physicsWorld->GetGravity();
                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::DragFloat3("Gravity", gravity.Ptr(), 0.1f, -100.0f, 100.0f, "%.2f m/s^2")) {
                    physicsWorld->SetGravity(gravity);
                }

                int fixedFrameRate = physicsWorld->GetFrameRate();
                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::SliderInt("Fixed frame rate", &fixedFrameRate, 15, 240, "%d Hz")) {
                    physicsWorld->SetFrameRate(fixedFrameRate);
                }

                float maximumAllowedTimeStep = physicsWorld->GetMaximumAllowedTimeStep();
                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::DragFloat("Maximum time step", &maximumAllowedTimeStep, 0.005f, 0.01f, 1.0f, "%.3f s")) {
                    physicsWorld->SetMaximumAllowedTimeStep(maximumAllowedTimeStep);
                }

                int solverIterations = physicsWorld->GetConstraintSolverIterations();
                ImGui::SetNextItemWidth(itemWidth);
                if (ImGui::SliderInt("Solver iterations", &solverIterations, 1, 100)) {
                    physicsWorld->SetConstraintSolverIterations(solverIterations);
                }
            } else {
                ImGui::TextColored(ImGuiWarningTextColor, "Physics world is unavailable.");
            }

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("System")) {
            ImGui::Text("CPU Cores: %i physical / %i logical",
                BE1::PlatformSystem::NumCPUCores(),
                BE1::PlatformSystem::NumCPUCoresIncludingHyperthreads());
            ImGui::Text("Render Thread: %s",
                renderSystem && renderSystem->IsUsingRenderThread() ? "Enabled" : "Disabled");
            ImGui::Text("Task Threads: %u",
                BE1::Engine::taskManager ? BE1::Engine::taskManager->NumThreads() : 0);
            ImGui::Text("Resolution: %u x %u",
                mainRenderContext->GetWidth(), mainRenderContext->GetHeight());
            ImGui::Separator();

            if (RHI::renderer) {
                const RHI::RendererInfo &rendererInfo = RHI::renderer->GetRendererInfo();

                ImGui::Text("RHI Backend: %s", rendererInfo.backendName);
                ImGui::Text("GPU Adapter: %s", rendererInfo.deviceName);
                ImGui::Text("Vendor ID: 0x%04X", rendererInfo.vendorId);
                ImGui::Text("Device ID: 0x%04X", rendererInfo.deviceId);
                ImGui::Separator();
                ImGui::Text("Dedicated VRAM: %s", BE1::Str::FormatBytes(rendererInfo.dedicatedVideoMemoryBytes).c_str());
                ImGui::Text("Dedicated System Memory: %s", BE1::Str::FormatBytes(rendererInfo.dedicatedSystemMemoryBytes).c_str());
                ImGui::Text("Shared System Memory: %s", BE1::Str::FormatBytes(rendererInfo.sharedSystemMemoryBytes).c_str());
            }

            ImGui::Separator();

            RHI::DisplayInfo displayInfo;
            if (mainRenderContext->GetDisplayInfo(displayInfo)) {
                ImGui::Text("HDR Active: %s", displayInfo.hdrActive ? "Yes" : "No");
                ImGui::Text("Min Luminance: %.3f nits", displayInfo.minLuminanceNits);
                ImGui::Text("Max Luminance: %.1f nits", displayInfo.maxLuminanceNits);
                ImGui::Text("Max Full-Frame Luminance: %.1f nits", displayInfo.maxFullFrameLuminanceNits);
                if (displayInfo.maxLinearOutputValue > 0.0f) {
                    ImGui::Text("Max Linear Output Value: %.3f", displayInfo.maxLinearOutputValue);
                } else {
                    ImGui::TextUnformatted("Max Linear Output Value: N/A");
                }
            } else {
                ImGui::TextUnformatted("Display Info: Unavailable");
            }

            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Debug")) {
            ImGui::Text("Mouse capture: %s", ImGui::GetIO().WantCaptureMouse ? "true" : "false");
            ImGui::Text("Keyboard capture: %s", ImGui::GetIO().WantCaptureKeyboard ? "true" : "false");
            ImGui::Separator();

            if (ImGui::Button("Take screenshot")) {
                TakeScreenshot();
            }

            if (ImGui::Button("Capture scene")) {
                pendingScreenshotCapture = true;
            }

            if (ImGui::Button("Capture environment cubemap")) {
                pendingEnvShotCapture = true;
            }

            if (ImGui::Button("Capture diffuse irradiance cubemap")) {
                pendingDiffuseIrradianceEnvShotCapture = true;
            }

            if (ImGui::Button("Capture specular prefiltered cubemap")) {
                pendingSpecularPrefilteredEnvShotCapture = true;
            }

            if (ImGui::Button("Generate GGX DFG LUT")) {
                pendingDFGSumGGXGeneration = true;
            }

            if (ImGui::Button(imguiShowDemoWindow ? "Hide ImGui Demo" : "Show ImGui Demo")) {
                imguiShowDemoWindow = !imguiShowDemoWindow;
            }

            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::PopTextWrapPos();
    ImGui::End();

    if (r_hiZDebugPreview.Get() != hiZDebugPreviewOpen) {
        r_hiZDebugPreview.Set(hiZDebugPreviewOpen);
    }

    BuildImGuiStatsPlotWindow();

    if (imguiShowDemoWindow) {
        ImGui::ShowDemoWindow(&imguiShowDemoWindow);
    }
}
#endif
