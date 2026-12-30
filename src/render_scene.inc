
void Renderer::renderScene(World& world, const FrameParams& fp, const std::vector<Particle>& parts) {
    Impl& I = *impl;
    if (!glReady) return;
    lastDrawQuads = 0;
    lastDrawCalls = 0;

    const float yawN = 0.f;
    (void)yawN;
    const Vec3 target = fp.camPos + fp.camFwd;
    Mat4 view = matLookAt(fp.camPos, target, fp.camUp);
    Mat4 proj = matPerspective(fp.fovY, (float)screenW / (float)screenH, 0.04f, std::max(60.f, fp.farDist));
    Mat4 vp = proj * view;
    Frustum fr;
    fr.fromVP(vp);

    const Vec3 sunColor(2.7f * fp.sunScale, 2.45f * fp.sunScale, 2.05f * fp.sunScale);
    const Vec3 skyAmb(0.34f * fp.ambient, 0.44f * fp.ambient, 0.60f * fp.ambient);
    const Vec3 gndAmb(0.23f * fp.ambient, 0.20f * fp.ambient, 0.18f * fp.ambient);
    const bool shadowOn = fp.shadows && I.shadowFbo != 0 && shadowSize > 0;

    // постобработка применяется ко всем проходам (мир, небо, частицы, модели)
    const float post[4] = {fp.exposure, fp.brightness, fp.contrast, fp.saturation};
    I.post[0] = post[0]; I.post[1] = post[1]; I.post[2] = post[2]; I.post[3] = post[3];
    I.gamma = std::max(1.2f, fp.gamma);
    I.curShadowSoft = clampf(fp.shadowSoft, 0.4f, 2.6f);
    const float aoStr = clampf(fp.aoStrength, 0.f, 1.5f);
    const float emisBoost = clampf(fp.emisBoost, 0.3f, 2.1f);
    const float specAmt = clampf(fp.specular, 0.f, 2.f);

    // ---------- теневой проход (только при изменении мира) ----------
    if (shadowOn && I.shadowDirty) {
        glBindFramebuffer(GL_FRAMEBUFFER, I.shadowFbo);
        glViewport(0, 0, shadowSize, shadowSize);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.0f, 4.0f);
        glUseProgram(I.depthProg);
        glUniformMatrix4fv(I.dLightVP, 1, GL_FALSE, I.lightVP.m);
        for (int cy = 0; cy < CHY; cy++)
            for (int cz = 0; cz < CHZ; cz++)
                for (int cx = 0; cx < CHX; cx++) {
                    int ci = (cy * CHZ + cz) * CHX + cx;
                    if (ci >= (int)chunkGpu.size()) continue;
                    const ChunkGpu& g = chunkGpu[ci];
                    if (g.quads <= 0 || !g.vao) continue;
                    glUniform3f(I.dOrigin, cx * CH * VOXEL, cy * CH * VOXEL, cz * CH * VOXEL);
                    glBindVertexArray(g.vao);
                    int q = std::min(g.quads, MAX_SHARED_QUADS);
                    glDrawElements(GL_TRIANGLES, q * 6, GL_UNSIGNED_INT, nullptr);
                    lastDrawCalls++;
                }
        glDisable(GL_POLYGON_OFFSET_FILL);
        glBindVertexArray(0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        I.shadowDirty = false;
    }

    // ---------- основной проход ----------
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, screenW, screenH);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // ---- небо ----
    {
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glUseProgram(I.skyProg);
        Mat4 invVP = invertMat4(vp);
        glUniformMatrix4fv(I.sInvVP, 1, GL_FALSE, invVP.m);
        glUniform3f(I.sCamPos, fp.camPos.x, fp.camPos.y, fp.camPos.z);
        glUniform3f(I.sSunDir, I.sunDir.x, I.sunDir.y, I.sunDir.z);
        glUniform1f(I.sTime, fp.time);
        glUniform3f(I.sFogColor, I.fogColorLin.x, I.fogColorLin.y, I.fogColorLin.z);
        glUniform3f(I.sZenith, 0.085f, 0.24f, 0.60f);
        glUniform1f(I.sClouds, clampf(fp.clouds, 0.f, 1.f));
        glUniform1f(I.sCloudOct, clampf(fp.cloudOct, 1.f, 6.f));
        glUniform4fv(I.sPost, 1, post);
        glUniform1f(I.sGamma, I.gamma);
        glBindVertexArray(I.skyVao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        lastDrawCalls++;
    }

    // ---- непрозрачные чанки ----
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glUseProgram(I.chunkProg);
    glUniformMatrix4fv(I.cVP, 1, GL_FALSE, vp.m);
    glUniformMatrix4fv(I.cLightVP, 1, GL_FALSE, I.lightVP.m);
    glUniform3f(I.cCamPos, fp.camPos.x, fp.camPos.y, fp.camPos.z);
    glUniform3f(I.cSunDir, I.sunDir.x, I.sunDir.y, I.sunDir.z);
    glUniform3f(I.cSunColor, sunColor.x, sunColor.y, sunColor.z);
    glUniform3f(I.cSkyAmb, skyAmb.x, skyAmb.y, skyAmb.z);
    glUniform3f(I.cGndAmb, gndAmb.x, gndAmb.y, gndAmb.z);
    glUniform3f(I.cFogColor, I.fogColorLin.x, I.fogColorLin.y, I.fogColorLin.z);
    glUniform1f(I.cFogDens, fp.fogDensity);
    glUniform1f(I.cAlpha, 1.f);
    glUniform1f(I.cShadowTexel, shadowSize > 0 ? 1.f / shadowSize : 0.f);
    glUniform1f(I.cShadowOn, shadowOn ? 1.f : 0.f);
    glUniform1f(I.cShadowSoft, I.curShadowSoft);
    glUniform1f(I.cAoStr, aoStr);
    glUniform1f(I.cEmis, emisBoost);
    glUniform1f(I.cSpec, specAmt);
    glUniform4fv(I.cPost, 1, post);
    glUniform1f(I.cGamma, I.gamma);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, I.shadowTex);
    glUniform1i(I.cShadow, 0);

    int drawnChunks = 0;
    std::vector<int> glassList;
    glassList.reserve(64);
    for (int cy = 0; cy < CHY; cy++)
        for (int cz = 0; cz < CHZ; cz++)
            for (int cx = 0; cx < CHX; cx++) {
                int ci = (cy * CHZ + cz) * CHX + cx;
                if (ci >= (int)chunkGpu.size()) continue;
                const ChunkGpu& g = chunkGpu[ci];
                if (g.quadsG > 0) glassList.push_back(ci);
                if (g.quads <= 0 || !g.vao) continue;
                Vec3 center((cx + 0.5f) * CH * VOXEL, (cy + 0.5f) * CH * VOXEL, (cz + 0.5f) * CH * VOXEL);
                if (!fr.sphere(center, 1.45f)) continue;
                glUniform3f(I.cOrigin, cx * CH * VOXEL, cy * CH * VOXEL, cz * CH * VOXEL);
                glBindVertexArray(g.vao);
                int q = std::min(g.quads, MAX_SHARED_QUADS);
                glDrawElements(GL_TRIANGLES, q * 6, GL_UNSIGNED_INT, nullptr);
                lastDrawQuads += q;
                lastDrawCalls++;
                drawnChunks++;
            }

    // ---- частицы (после непрозрачного, до стекла — стекло прозрачное) ----
    int nParts = (int)std::min((size_t)parts.size(), (size_t)I.partCap);
    if (nParts > 0) {
        I.partData.resize((size_t)nParts * 13);
        for (int i = 0; i < nParts; i++) {
            const Particle& p = parts[i];
            float* d = &I.partData[i * 13];
            d[0] = p.pos.x; d[1] = p.pos.y; d[2] = p.pos.z; d[3] = p.size;
            d[4] = p.r; d[5] = p.g; d[6] = p.b; d[7] = p.a;
            d[8] = p.qx; d[9] = p.qy; d[10] = p.qz; d[11] = p.qw;
            d[12] = p.emis;
        }
        glUseProgram(I.partProg);
        glUniformMatrix4fv(I.pVP, 1, GL_FALSE, vp.m);
        glUniformMatrix4fv(I.pLightVP, 1, GL_FALSE, I.lightVP.m);
        glUniform3f(I.pCamPos, fp.camPos.x, fp.camPos.y, fp.camPos.z);
        glUniform3f(I.pSunDir, I.sunDir.x, I.sunDir.y, I.sunDir.z);
        glUniform3f(I.pSunColor, sunColor.x, sunColor.y, sunColor.z);
        glUniform3f(I.pSkyAmb, skyAmb.x, skyAmb.y, skyAmb.z);
        glUniform3f(I.pGndAmb, gndAmb.x, gndAmb.y, gndAmb.z);
        glUniform3f(I.pFogColor, I.fogColorLin.x, I.fogColorLin.y, I.fogColorLin.z);
        glUniform1f(I.pFogDens, fp.fogDensity);
        glUniform1f(I.pShadowTexel, shadowSize > 0 ? 1.f / shadowSize : 0.f);
        glUniform1f(I.pShadowOn, (shadowOn && fp.particleShadow) ? 1.f : 0.f);
        glUniform1f(I.pShadowSoft, I.curShadowSoft);
        glUniform1f(I.pEmis, emisBoost);
        glUniform4fv(I.pPost, 1, post);
        glUniform1f(I.pGamma, I.gamma);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, I.shadowTex);
        glUniform1i(I.pShadow, 0);
        glDisable(GL_CULL_FACE);
        glBindVertexArray(I.partVao);
        glBindBuffer(GL_ARRAY_BUFFER, I.partVbo);
        glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(I.partData.size() * 4), I.partData.data());
        glDrawElementsInstanced(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, nullptr, nParts);
        lastDrawCalls++;
        glEnable(GL_CULL_FACE);
    }

    // ---- стекло ----
    if (!glassList.empty()) {
        glUseProgram(I.chunkProg);
        glUniformMatrix4fv(I.cVP, 1, GL_FALSE, vp.m);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glUniform1f(I.cAlpha, clampf(fp.glassAlpha, 0.15f, 0.85f));
        for (int ci : glassList) {
            const ChunkGpu& g = chunkGpu[ci];
            if (g.quadsG <= 0 || !g.vaoG) continue;
            int cx = ci % CHX, cz = (ci / CHX) % CHZ, cy = ci / (CHX * CHZ);
            Vec3 center((cx + 0.5f) * CH * VOXEL, (cy + 0.5f) * CH * VOXEL, (cz + 0.5f) * CH * VOXEL);
            if (!fr.sphere(center, 1.45f)) continue;
            glUniform3f(I.cOrigin, cx * CH * VOXEL, cy * CH * VOXEL, cz * CH * VOXEL);
            glBindVertexArray(g.vaoG);
            int q = std::min(g.quadsG, MAX_SHARED_QUADS);
            glDrawElements(GL_TRIANGLES, q * 6, GL_UNSIGNED_INT, nullptr);
            lastDrawQuads += q;
            lastDrawCalls++;
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    glBindVertexArray(0);
}

// ============================ модели Sculta ============================
bool Renderer::loadModels(const std::vector<uint8_t>& data) {
    if (data.size() < 8 || std::memcmp(data.data(), "LMD1", 4) != 0) return false;
    const uint8_t* p = data.data();
    size_t off = 4;
    auto rd32 = [&]() { uint32_t v; std::memcpy(&v, p + off, 4); off += 4; return v; };
    uint32_t count = rd32();
    for (uint32_t mi = 0; mi < count; mi++) {
        if (off + 32 > data.size()) break;
        Model m;
        char name[25];
        std::memcpy(name, p + off, 24); name[24] = 0; off += 24;
        m.name = name;
        uint32_t vc = rd32(), ic = rd32();
        size_t vbytes = (size_t)vc * 24, ibytes = (size_t)ic * 4;
        if (off + vbytes + ibytes > data.size()) break;
        glGenVertexArrays(1, &m.vao);
        glBindVertexArray(m.vao);
        glGenBuffers(1, &m.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vbytes, p + off, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_BYTE, GL_TRUE, 24, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 24, (void*)16);
        off += vbytes;
        glGenBuffers(1, &m.ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)ibytes, p + off, GL_STATIC_DRAW);
        off += ibytes;
        glBindVertexArray(0);
        m.icount = (int)ic;
        models.push_back(m);
    }
    LOGI("Renderer: загружено моделей Sculta: %d", (int)models.size());
    return !models.empty();
}

int Renderer::modelId(const char* name) const {
    for (size_t i = 0; i < models.size(); i++)
        if (models[i].name == name) return (int)i;
    return -1;
}

void Renderer::drawViewmodel(int modelId, const Mat4& mvp, const Mat4& modelView, const Vec3& sunView, float dim) {
    Impl& I = *impl;
    if (modelId < 0 || modelId >= (int)models.size()) return;
    const Model& m = models[modelId];
    glUseProgram(I.modelProg);
    glUniformMatrix4fv(I.mVP, 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(I.mModel, 1, GL_FALSE, modelView.m);
    glUniform3f(I.mCamPos, 0.f, 0.f, 0.f);
    glUniform3f(I.mSunDir, sunView.x, sunView.y, sunView.z);
    glUniform3f(I.mSunColor, 1.9f, 1.75f, 1.5f);
    glUniform3f(I.mSkyAmb, 0.42f, 0.50f, 0.62f);
    glUniform3f(I.mGndAmb, 0.34f, 0.30f, 0.27f);
    glUniform3f(I.mFogColor, 0, 0, 0);
    glUniform1f(I.mFogDens, 0.f);
    glUniform1f(I.mShadowOn, 0.f);
    glUniform1f(I.mShadowTexel, 0.f);
    glUniform1f(I.mDim, dim);
    glUniform1f(I.mAmbScale, 1.25f);
    glUniform1f(I.mSpec, 1.f);
    glUniform1f(I.mShadowSoft, I.curShadowSoft);
    glUniform4fv(I.mPost, 1, I.post);
    glUniform1f(I.mGamma, I.gamma);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(m.vao);
    glDrawElements(GL_TRIANGLES, m.icount, GL_UNSIGNED_INT, nullptr);
    lastDrawCalls++;
    glEnable(GL_CULL_FACE);
    glBindVertexArray(0);
}

void Renderer::drawWorldModel(int modelId, const Mat4& mvp, const Mat4& model, const Vec3& camPos, float fogDensity, float dim) {
    Impl& I = *impl;
    if (modelId < 0 || modelId >= (int)models.size()) return;
    const Model& m = models[modelId];
    glUseProgram(I.modelProg);
    glUniformMatrix4fv(I.mVP, 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(I.mModel, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(I.mLightVP, 1, GL_FALSE, I.lightVP.m);
    glUniform3f(I.mCamPos, camPos.x, camPos.y, camPos.z);
    glUniform3f(I.mSunDir, I.sunDir.x, I.sunDir.y, I.sunDir.z);
    glUniform3f(I.mSunColor, 2.7f, 2.45f, 2.05f);
    glUniform3f(I.mSkyAmb, 0.34f, 0.44f, 0.60f);
    glUniform3f(I.mGndAmb, 0.23f, 0.20f, 0.18f);
    glUniform3f(I.mFogColor, I.fogColorLin.x, I.fogColorLin.y, I.fogColorLin.z);
    glUniform1f(I.mFogDens, fogDensity);
    glUniform1f(I.mShadowOn, (I.shadowFbo && shadowSize > 0) ? 1.f : 0.f);
    glUniform1f(I.mShadowTexel, shadowSize > 0 ? 1.f / shadowSize : 0.f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, I.shadowTex);
    glUniform1i(I.mShadow, 0);
    glUniform1f(I.mDim, dim);
    glUniform1f(I.mAmbScale, 1.0f);
    glUniform1f(I.mSpec, 1.f);
    glUniform1f(I.mShadowSoft, I.curShadowSoft);
    glUniform4fv(I.mPost, 1, I.post);
    glUniform1f(I.mGamma, I.gamma);
    glBindVertexArray(m.vao);
    glDrawElements(GL_TRIANGLES, m.icount, GL_UNSIGNED_INT, nullptr);
    lastDrawCalls++;
    glBindVertexArray(0);
}
