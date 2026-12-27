#include "SceneSerializer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "../Core/Utf8Path.h"

namespace Nebula
{
    namespace
    {
        constexpr int FormatVersion = 1;

        std::string Number(double v)
        {
            char buffer[40];
            std::snprintf(buffer, sizeof(buffer), "%.17g", v);
            return buffer;
        }

        // Tırnaklı dize: " ve \ kaçışlanır.
        std::string Quote(const std::string& s)
        {
            std::string out = "\"";
            for (char c : s)
            {
                if (c == '"' || c == '\\') out += '\\';
                if (c == '\n') { out += "\\n"; continue; }
                out += c;
            }
            out += '"';
            return out;
        }

        bool ReadQuoted(std::istringstream& in, std::string& out)
        {
            in >> std::ws;
            if (in.get() != '"') return false;
            out.clear();
            for (int c = in.get(); c != EOF; c = in.get())
            {
                if (c == '"') return true;
                if (c == '\\')
                {
                    const int next = in.get();
                    if (next == EOF) return false;
                    out += next == 'n' ? '\n' : static_cast<char>(next);
                    continue;
                }
                out += static_cast<char>(c);
            }
            return false;
        }

        const char* ModeKey(SimulationMode m) { return m == SimulationMode::Game ? "Game" : "Physics"; }
        const char* ShapeKey(ColliderShape s) { return s == ColliderShape::Plane ? "Plane" : "Sphere"; }

    }

    std::string SceneSerializer::QuoteText(const std::string& text) { return Quote(text); }
    bool SceneSerializer::ReadQuotedText(std::istringstream& in, std::string& out) { return ReadQuoted(in, out); }
    std::string SceneSerializer::NumberText(double value) { return Number(value); }

    void SceneSerializer::WriteEntity(std::ostream& o, const Entity& e)
    {
        o << "entity " << Quote(e.name) << " " << e.id << "\n";
        o << "  active " << e.active << "\n";
        const TransformComponent& t = e.transform;
        o << "  transform " << Number(t.position.x) << " " << Number(t.position.y) << " " << Number(t.position.z) << " "
          << Number(t.rotationDeg.x) << " " << Number(t.rotationDeg.y) << " " << Number(t.rotationDeg.z) << " "
          << Number(t.scale.x) << " " << Number(t.scale.y) << " " << Number(t.scale.z) << "\n";
        if (e.meshRenderer)
        {
            const MeshRendererComponent& mr = *e.meshRenderer;
            o << "  mesh " << Quote(mr.mesh) << " " << mr.visible << "\n";
            if (mr.useColor) o << "  color " << Number(mr.color[0]) << " " << Number(mr.color[1]) << " " << Number(mr.color[2]) << "\n";
            const SurfaceMaterial& m = mr.material;
            o << "  material " << Number(m.baseColor[0]) << " " << Number(m.baseColor[1]) << " " << Number(m.baseColor[2]) << " "
              << Number(m.baseColor[3]) << " " << Number(m.metallic) << " " << Number(m.roughness) << " " << Number(m.emissive[0]) << " "
              << Number(m.emissive[1]) << " " << Number(m.emissive[2]) << " " << Number(m.emissiveStrength) << " " << Number(m.normalScale) << " "
              << Number(m.occlusionStrength) << " " << Number(m.uvScale) << " " << Number(m.alphaCutoff) << " " << m.doubleSided << "\n";
            if (m.blend) o << "  blend 1\n";
            if (!m.baseColorMap.empty() || !m.metallicRoughnessMap.empty() || !m.normalMap.empty() || !m.occlusionMap.empty() || !m.emissiveMap.empty())
                o << "  maps " << Quote(m.baseColorMap) << " " << Quote(m.metallicRoughnessMap) << " " << Quote(m.normalMap) << " "
                  << Quote(m.occlusionMap) << " " << Quote(m.emissiveMap) << "\n";
            if (!m.imagery.empty()) o << "  imagery " << Quote(m.imagery) << "\n";
            if (!m.nightImagery.empty()) o << "  nightimagery " << Quote(m.nightImagery) << "\n";
            if (!m.detailMap.empty())
                o << "  surfacedetail " << Quote(m.detailMap) << " " << Number(m.detailTile) << " " << Number(m.detailStrength) << "\n";
            if (!mr.castShadows || !mr.receiveShadows) o << "  shadows " << mr.castShadows << " " << mr.receiveShadows << "\n";
            if (mr.emissiveScale != 1.0f) o << "  emissivescale " << Number(mr.emissiveScale) << "\n";
            if (!mr.useModelMaterials) o << "  modelMaterials 0\n";
        }
        if (e.light)
        {
            const LightComponent& l = *e.light;
            o << "  light " << Number(l.color[0]) << " " << Number(l.color[1]) << " " << Number(l.color[2]) << " " << Number(l.intensity) << " "
              << Number(l.range) << " " << l.enabled << "\n";
            if (l.blinkPeriod > 0.0f)
                o << "  lightblink " << Number(l.blinkPeriod) << " " << Number(l.blinkOn) << " " << Number(l.blinkPhase) << "\n";
            if (l.cyclePeriod > 0.0f) o << "  lightcycle " << Number(l.cyclePeriod) << " " << Number(l.cyclePhase) << "\n";
        }
        if (e.rigidBody)
        {
            const RigidBodyComponent& rb = *e.rigidBody;
            // Fizik konumu Transform ile eşleşiyorsa double değer yazılır; dışarıdan değiştirilmişse Transform geçerlidir.
            const bool synced = rb.simSynced && rb.writtenPosition.x == t.position.x && rb.writtenPosition.y == t.position.y &&
                rb.writtenPosition.z == t.position.z;
            const double x = synced ? rb.simPosition[0] : t.position.x;
            const double y = synced ? rb.simPosition[1] : t.position.y;
            const double z = synced ? rb.simPosition[2] : t.position.z;
            o << "  rigidbody " << Number(rb.mass) << " " << Number(rb.velocity[0]) << " " << Number(rb.velocity[1]) << " "
              << Number(rb.velocity[2]) << " " << Number(x) << " " << Number(y) << " " << Number(z) << " "
              << rb.useGravity << " " << rb.mutualGravity << " " << rb.kinematic << "\n";
            if (rb.drag != 0.0) o << "  drag " << Number(rb.drag) << "\n";
        }
        if (e.collider)
        {
            const ColliderComponent& c = *e.collider;
            o << "  collider " << ShapeKey(c.shape) << " " << Number(c.radius) << " " << Number(c.restitution) << " " << Number(c.friction) << "\n";
            // Kraterler: merkez yönü (birim) ve kenar sırtı yarıçapı (m); çarpıştırıcı satırından sonra gelir.
            for (const CraterFeature& k : c.craters)
                o << "  crater " << Number(k.direction[0]) << " " << Number(k.direction[1]) << " " << Number(k.direction[2]) << " "
                  << Number(k.radius) << "\n";
            // Tesviye bölgeleri: merkez yönü, düz yarıçap, geçiş genişliği, yükseklik (m).
            for (const TerrainPad& p : c.pads)
                o << "  pad " << Number(p.direction[0]) << " " << Number(p.direction[1]) << " " << Number(p.direction[2]) << " "
                  << Number(p.radius) << " " << Number(p.blend) << " " << Number(p.height) << "\n";
            // Topoğrafya: yol (boşluksuz), taban, ölçek ve 3×3 gövde çerçevesi.
            if (!c.reliefMap.empty())
            {
                o << "  relief " << c.reliefMap << " " << Number(c.reliefBase) << " " << Number(c.reliefScale);
                for (double v : c.reliefFrame) o << " " << Number(v);
                o << "\n";
                if (!c.reliefPatch.empty())
                {
                    o << "  reliefpatch " << c.reliefPatch;
                    for (double v : c.reliefPatchWindow) o << " " << Number(v);
                    o << " " << Number(c.reliefPatchBlend) << "\n";
                }
            }
        }
        if (e.rockField)
        {
            const RockFieldComponent& r = *e.rockField;
            o << "  rockfield " << r.seed << " " << Number(r.coverage) << " " << Number(r.minDiameter) << " " << Number(r.maxDiameter) << "\n";
            for (const std::string& mesh : r.meshes) o << "  rockmesh " << Quote(mesh) << "\n";
            for (const RockFieldComponent::Clearing& c : r.clearings)
                o << "  rockclear " << Number(c.direction[0]) << " " << Number(c.direction[1]) << " " << Number(c.direction[2]) << " "
                  << Number(c.radius) << "\n";
        }
        if (e.rotator)
        {
            const RotatorComponent& r = *e.rotator;
            o << "  rotator " << Number(r.degreesPerSecond.x) << " " << Number(r.degreesPerSecond.y) << " " << Number(r.degreesPerSecond.z)
              << " " << r.enabled << "\n";
        }
        if (e.marker)
        {
            const MarkerComponent& m = *e.marker;
            o << "  marker " << QuoteText(m.label) << " " << Number(m.color[0]) << " " << Number(m.color[1]) << " " << Number(m.color[2]) << " "
              << Number(m.bodyRadius) << " " << m.showDistance << "\n";
        }
        if (e.celestial)
        {
            const CelestialBodyComponent& c = *e.celestial;
            o << "  celestial " << c.body << " " << c.parent << " " << Number(c.semiMajorAxis) << " " << Number(c.eccentricity) << " "
              << Number(c.inclinationDeg) << " " << Number(c.raanDeg) << " " << Number(c.argPeriapsisDeg) << " " << Number(c.meanAnomalyDeg) << "\n";
        }
        if (e.combat)
        {
            // Savaş (Engine/Combat/CombatTypes.h): takım, dayanım (J), lazer soğurma oranı; isabet kutuları; silahlar; otonomi.
            const CombatComponent& c = *e.combat;
            o << "  combat " << c.team << " " << Number(c.hullMax) << " " << Number(c.absorptivity) << "\n";
            for (const HitBox& h : c.hitboxes)
                o << "  hitbox " << Number(h.center[0]) << " " << Number(h.center[1]) << " " << Number(h.center[2]) << " "
                  << Number(h.half[0]) << " " << Number(h.half[1]) << " " << Number(h.half[2]) << "\n";
            for (const WeaponSpec& w : c.weapons)
            {
                // weapon tür "ad" ağız(3) eksen(3) atım aralık menzil | kütle hız ömür | güç λ w₀ M² verim C A ε T_sınır |
                // itki Δv N v_yaklaşma | ağ_yarıçapı açılma en_büyük_hız kit_itkisi kit_Δv | taret_yalpası (°)
                o << "  weapon " << WeaponKindName(w.kind) << " " << QuoteText(w.name) << " " << Number(w.mount[0]) << " " << Number(w.mount[1]) << " "
                  << Number(w.mount[2]) << " " << Number(w.axis[0]) << " " << Number(w.axis[1]) << " " << Number(w.axis[2]) << " " << w.ammo << " "
                  << Number(w.interval) << " " << Number(w.range) << " " << Number(w.projectileMass) << " " << Number(w.muzzleSpeed) << " "
                  << Number(w.projectileLife) << " " << Number(w.laserPower) << " " << Number(w.wavelength) << " " << Number(w.beamWaist) << " "
                  << Number(w.beamQuality) << " " << Number(w.efficiency) << " " << Number(w.heatCapacity) << " " << Number(w.radiatorArea) << " "
                  << Number(w.emissivity) << " " << Number(w.temperatureLimit) << " " << Number(w.thrust) << " " << Number(w.deltaV) << " "
                  << Number(w.navigationGain) << " " << Number(w.closingSpeed) << " " << Number(w.netRadius) << " " << Number(w.netDeployTime) << " "
                  << Number(w.netMaxSpeed) << " " << Number(w.deorbitThrust) << " " << Number(w.deorbitDeltaV) << " " << Number(w.gimbalDeg) << "\n";
                // weaponfx enerji alan_yarıçapı alan_enerjisi sersemletme salvo salvo_aralığı (bir üstteki silah; kurgu silahlar)
                if (w.energyCost > 0.0 || w.blastRadius > 0.0 || w.blastEnergy > 0.0 || w.stunTime > 0.0 || w.salvo > 1)
                    o << "  weaponfx " << Number(w.energyCost) << " " << Number(w.blastRadius) << " " << Number(w.blastEnergy) << " "
                      << Number(w.stunTime) << " " << w.salvo << " " << Number(w.salvoDelay) << "\n";
            }
            // defense kalkan(J) yenilenme(J/s) gecikme(s) enerji(EN) yenilenme(EN/s)
            if (c.shieldMax > 0.0 || c.energyMax > 0.0)
                o << "  defense " << Number(c.shieldMax) << " " << Number(c.shieldRegen) << " " << Number(c.shieldDelay) << " "
                  << Number(c.energyMax) << " " << Number(c.energyRegen) << "\n";
            for (int i = 0; i < AbilityCount; ++i)
                if (c.abilities[i].available)
                    o << "  ability " << AbilityKindName(static_cast<AbilityKind>(i)) << " " << Number(c.abilities[i].energyCost) << " "
                      << Number(c.abilities[i].cooldown) << " " << Number(c.abilities[i].duration) << " " << Number(c.abilities[i].radius) << " "
                      << Number(c.abilities[i].strength) << "\n";
            if (c.aiSpeed != 25.0 || c.rank != 0 || c.jamRadius > 0.0)
                o << "  combatrank " << c.rank << " " << Number(c.aiSpeed) << " " << Number(c.jamRadius) << "\n";
            if (c.autonomy != CombatAutonomy::None)
                o << "  autonomy " << CombatAutonomyName(c.autonomy) << " " << QuoteText(c.autonomyTarget) << " " << Number(c.standoff) << "\n";
        }
        if (e.trail)
        {
            const TrailComponent& tr = *e.trail;
            o << "  trail " << tr.maxPoints << " " << Number(tr.minSpacing) << " " << Number(tr.color[0]) << " " << Number(tr.color[1]) << " "
              << Number(tr.color[2]) << " " << Number(tr.color[3]);
            if (tr.curveTolerance > 0.0f || !tr.reference.empty())
            {
                o << " " << Number(tr.curveTolerance) << " ";
                o << Quote(tr.reference);
            }
            o << "\n";
        }
        if (e.orbitLine)
        {
            const OrbitLineComponent& ol = *e.orbitLine;
            o << "  orbitline " << Number(ol.color[0]) << " " << Number(ol.color[1]) << " " << Number(ol.color[2]) << " "
              << Number(ol.color[3]) << " " << ol.segments << " " << Number(ol.tunnelHalfWidth) << "\n";
        }
        if (e.atmosphere)
        {
            const AtmosphereComponent& a = *e.atmosphere;
            o << "  atmosphere " << Number(a.equatorialRadius) << " " << Number(a.polarRadius) << " " << Number(a.height);
            for (float x : a.rayleigh) o << " " << Number(x);
            o << " " << Number(a.rayleighHeight) << " " << Number(a.mieScattering) << " " << Number(a.mieExtinction) << " "
              << Number(a.mieHeight) << " " << Number(a.mieG) << "\n";
            if (!a.cloudMap.empty())
                o << "  clouds " << Quote(a.cloudMap) << " " << Number(a.cloudAltitude) << " " << Number(a.cloudAlbedo) << "\n";
        }
        if (e.cockpit)
        {
            const CockpitComponent& c = *e.cockpit;
            o << "  cockpit";
            for (float x : c.eye) o << " " << Number(x);
            for (float x : c.forward) o << " " << Number(x);
            for (float x : c.up) o << " " << Number(x);
            o << " " << Number(c.fovDeg) << "\n";
        }
        if (e.cabin)
        {
            const CabinComponent& c = *e.cabin;
            o << "  cabin " << Number(c.floor) << " " << Number(c.eyeHeight) << " " << c.lightMode << "\n";
            for (const CabinSeat& s : c.seats)
                o << "  cabinseat " << Quote(s.name) << " " << Number(s.eye[0]) << " " << Number(s.eye[1]) << " " << Number(s.eye[2]) << " "
                  << Number(s.yawDeg) << " " << Number(s.stand[0]) << " " << Number(s.stand[1]) << "\n";
            for (const CabinArea& a : c.areas)
                o << "  cabinarea " << Number(a.min[0]) << " " << Number(a.min[1]) << " " << Number(a.max[0]) << " " << Number(a.max[1]) << "\n";
            for (size_t i = 0; i < c.seats.size(); ++i)
                if (c.seats[i].consoleFovDeg > 0.0f) o << "  cabinconsole " << i << " " << Number(c.seats[i].consoleFovDeg) << "\n";
            if (c.roomMin[0] < c.roomMax[0])
            {
                o << "  cabinroom";
                for (float x : c.roomMin) o << " " << Number(x);
                for (float x : c.roomMax) o << " " << Number(x);
                if (c.roomCorner > 0.0f) o << " " << Number(c.roomCorner);
                o << "\n";
            }
        }
        if (e.crewPart) o << "  crewpart " << Quote(e.crewPart->vehicle) << " " << BodyPartName(e.crewPart->part) << "\n";
        if (e.vehicle)
        {
            const VehicleSpec& v = e.vehicle->spec;
            o << "  vehicle " << Number(v.dryMass) << " " << Number(v.fuel) << " " << Number(v.thrust) << " " << Number(v.isp) << " "
              << Number(v.radius) << " " << Number(v.height) << " " << Number(v.translateThrust) << " " << Number(v.maxTorque) << " "
              << Number(v.maxRate) << " " << Number(v.rcsThruster) << " " << Number(v.rcsIsp) << " " << (v.autoStage ? 1 : 0) << "\n";
            for (const StageSpec& st : v.stages)
            {
                o << "  stage " << Quote(st.entity) << " " << Number(st.dryMass) << " " << Number(st.fuel) << " " << Number(st.thrust)
                  << " " << Number(st.isp) << " " << Number(st.offset) << " " << Number(st.length)
                  << ((st.seaLevelThrust != 0.0 || st.parallel || st.withNext || st.side[0] != 0.0 || st.side[1] != 0.0 || st.controlTorque != 0.0 || st.thrustEnd != 0.0)
                          ? " " + Number(st.seaLevelThrust) + " " + (st.parallel ? "1" : "0") + " " + (st.withNext ? "1" : "0") + " "
                                + Number(st.side[0]) + " " + Number(st.side[1]) + " " + Number(st.controlTorque) + " " + Number(st.thrustEnd)
                          : std::string())
                  << "\n";
                if (VehicleDynamics::HasFreeFlight(st))
                    o << "  stagesep " << Number(st.sepThrust) << " " << Number(st.sepDuration) << " " << Number(st.sepTilt) << " "
                      << Number(st.sepPoint) << " " << Number(st.sepArm) << " " << Number(st.bodyLength) << " "
                      << Number(st.bodyDiameter) << " " << Number(st.noseLength) << " " << Number(st.axialCd) << " "
                      << Number(st.crossflowCd) << "\n";
                if (st.inertia[0] > 0.0)
                    o << "  stageinertia " << Number(st.inertia[0]) << " " << Number(st.inertia[1]) << " " << Number(st.inertia[2]) << " "
                      << Number(st.inertia[3]) << " " << Number(st.inertia[4]) << " " << Number(st.inertia[5]) << "\n";
                if (st.jettisonTime > 0.0) o << "  stagejettison " << Number(st.jettisonTime) << "\n";
                if (st.sepSpring) o << "  stagesepspring 1\n";
                if (!st.label.empty()) o << "  stagelabel " << Quote(st.label) << "\n";
                if (!st.stackLabel.empty()) o << "  stagestacklabel " << Quote(st.stackLabel) << "\n";
                if (st.after)
                {
                    const VehicleConfiguration& c = *st.after;
                    o << "  stageafter " << Number(c.radius) << " " << Number(c.height) << " " << Number(c.maxRate) << " " << (c.coastSunTail ? 1 : 0);
                    for (double x : c.holdDeadband) o << " " << Number(x);
                    o << " " << Number(c.holdRateDeadband);
                    for (double x : c.chaseForward) o << " " << Number(x);
                    for (double x : c.chaseUp) o << " " << Number(x);
                    o << " " << Number(c.chasePitchDeg) << " " << Number(c.chaseSideDeg) << "\n";
                }
                for (const HullCapsule& c : st.hull)
                    o << "  stagehull " << Number(c.y0) << " " << Number(c.y1) << " " << Number(c.radius) << " " << Number(c.x) << " "
                      << Number(c.z) << "\n";
                for (const EngineMount& m : st.engines)
                    o << "  stageengine " << Number(m.position[0]) << " " << Number(m.position[1]) << " " << Number(m.position[2]) << " "
                      << Number(m.maxAngle[0]) << " " << Number(m.maxAngle[1]) << " " << Number(m.maxRate) << " " << Number(m.exitDistance) << "\n";
            }
            for (const HullCapsule& c : v.hull)
                o << "  hull " << Number(c.y0) << " " << Number(c.y1) << " " << Number(c.radius) << " " << Number(c.x) << " "
                  << Number(c.z) << "\n";
            if (v.dragArea > 0.0) o << "  aero " << Number(v.dragArea) << "\n";
            if (v.rcsTorqueLimit[0] > 0.0 || v.rcsTorqueLimit[1] > 0.0 || v.rcsTorqueLimit[2] > 0.0)
                o << "  rcstorque " << Number(v.rcsTorqueLimit[0]) << " " << Number(v.rcsTorqueLimit[1]) << " " << Number(v.rcsTorqueLimit[2]) << "\n";
            if (v.coastSunTail || v.holdDeadband[0] > 0.0 || v.holdDeadband[1] > 0.0 || v.holdDeadband[2] > 0.0)
                o << "  coast " << (v.coastSunTail ? 1 : 0) << " " << Number(v.holdDeadband[0]) << " " << Number(v.holdDeadband[1]) << " "
                  << Number(v.holdDeadband[2]) << " " << Number(v.holdRateDeadband) << "\n";
            if (const auto& a = e.vehicle->ascent)
                o << "  ascent " << Number(a->perigeeAltitude) << " " << Number(a->apogeeAltitude) << " " << Number(a->cutoffAltitude) << " "
                  << Number(a->azimuthDeg) << " " << Number(a->verticalTime) << " " << Number(a->pitchKickDeg) << " "
                  << Number(a->pitchKickDuration) << " " << Number(a->jettisonTime) << " " << Number(a->separationDelay) << " "
                  << Number(a->referenceRadius) << "\n";
            if (const auto& m = e.vehicle->maneuvers)
            {
                o << "  apsisprogram " << (m->separateAtEnd ? 1 : 0) << " " << Number(m->separationDelay) << " " << Number(m->leadTime) << " "
                  << Number(m->referenceRadius) << "\n";
                for (const ApsisBurn& b : m->burns)
                {
                    if (b.atTime >= 0.0) o << "  flybycorrection " << Number(b.atTime) << " " << b.flybyBody << " " << Number(b.targetAltitude) << " " << Number(b.returnPeriapsisAltitude) << "\n";
                    else if (b.flybyBody >= 0) o << "  flybyburn " << (b.atApoapsis ? "apo" : "peri") << " " << b.flybyBody << " " << Number(b.targetAltitude) << " " << (b.freeReturn ? 1 : 0) << "\n";
                    else o << "  apsisburn " << (b.atApoapsis ? "apo" : "peri") << " " << Number(b.targetAltitude) << "\n";
                }
            }
            if (const auto& p = e.vehicle->entry)
                o << "  entryprogram " << Number(p->interfaceAltitude) << " " << Number(p->referenceRadius) << " " << Number(p->targetFpaDeg) << " "
                  << Number(p->correctionTime) << " " << Number(p->separationLead) << " " << Number(p->raiseLead) << " "
                  << Number(p->raiseThresholdDeg) << " " << Number(p->leadTime) << "\n";
            if (e.vehicle->holdLvlh) o << "  attitudehold lvlh\n";
            if (e.vehicle->chaseAxes)
            {
                const VehicleComponent& cv = *e.vehicle;
                o << "  chase " << Number(cv.chaseForward[0]) << " " << Number(cv.chaseForward[1]) << " " << Number(cv.chaseForward[2]) << " "
                  << Number(cv.chaseUp[0]) << " " << Number(cv.chaseUp[1]) << " " << Number(cv.chaseUp[2]) << " " << Number(cv.chasePitchDeg) << " " << Number(cv.chaseSideDeg) << "\n";
            }
            if (!e.vehicle->hudLeft.empty() || !e.vehicle->hudRight.empty())
            {
                auto list = [](const std::vector<std::string>& v) {
                    std::string s;
                    for (const std::string& x : v) s += (s.empty() ? "" : ",") + x;
                    return s.empty() ? std::string("-") : s;
                };
                o << "  hud left " << list(e.vehicle->hudLeft) << " right " << list(e.vehicle->hudRight) << "\n";
            }
        }
        if (e.dockingPort)
        {
            o << "  dockport";
            for (float x : e.dockingPort->position) o << " " << Number(x);
            for (float x : e.dockingPort->axis) o << " " << Number(x);
            o << "\n";
        }
        if (e.thruster)
        {
            const ThrusterComponent& th = *e.thruster;
            o << "  thruster " << Quote(th.vehicle);
            for (float x : th.mount) o << " " << Number(x);
            for (float x : th.direction) o << " " << Number(x);
            o << " " << Number(th.radius) << " " << Number(th.length) << " " << Number(th.minLength) << " " << th.group;
            for (float x : th.pivot) o << " " << Number(x);
            if (th.smoke > 0.0f) o << " " << Number(th.smoke);
            o << "\n";
            if (th.thrust > 0.0f || th.reactionTorque != 0.0f)
                o << "  thrusterforce " << Number(th.thrust) << " " << Number(th.reactionTorque) << "\n";
            if (th.plume.enabled)
            {
                const ThrusterComponent::Plume& pl = th.plume;
                o << "  thrusterplume " << Number(pl.chamberPressure) << " " << Number(pl.areaRatio) << " " << Number(pl.gamma) << " "
                  << Number(pl.luminance);
                for (float x : pl.color) o << " " << Number(x);
                o << " " << Number(pl.opticalDepth) << " " << Number(pl.diamonds);
                for (float x : pl.diamondColor) o << " " << Number(x);
                o << "\n";
            }
        }
        if (e.appendage)
        {
            const AppendageComponent& a = *e.appendage;
            o << "  appendage " << Quote(a.parent);
            for (float x : a.pivot) o << " " << Number(x);
            for (float x : a.mountDeg) o << " " << Number(x);
            for (float x : a.axis) o << " " << Number(x);
            o << " " << Number(a.stowedDeg) << " " << Number(a.deployedDeg) << " " << Number(a.deployStart) << " "
              << Number(a.deployDuration) << "\n";
            if (a.trackSun)
            {
                o << "  appendagetrack";
                for (float x : a.trackAxis) o << " " << Number(x);
                for (float x : a.normal) o << " " << Number(x);
                o << " " << Number(a.trackRateDeg) << "\n";
            }
            if (a.mass > 0.0)
            {
                o << "  appendagemass " << Number(a.mass);
                for (float x : a.com) o << " " << Number(x);
                for (float x : a.inertia) o << " " << Number(x);
                o << "\n";
            }
        }
        if (e.playerController)
        {
            const PlayerControllerComponent& pc = *e.playerController;
            o << "  player " << Number(pc.moveForce) << " " << Number(pc.jumpImpulse) << " " << Number(pc.respawnHeight) << " "
              << pc.cameraFollows << " " << pc.enabled << "\n";
        }
        if (e.script) o << "  script " << Quote(e.script->className) << " " << e.script->enabled << "\n";
        if (e.physicsMaterial) o << "  physmat " << Quote(e.physicsMaterial->material) << " " << e.physicsMaterial->massFromVolume << "\n";
        if (e.pickup) o << "  pickup " << e.pickup->value << " " << Number(e.pickup->radius) << "\n";
        if (e.trigger)
        {
            const TriggerComponent& tr = *e.trigger;
            o << "  trigger " << Number(tr.halfExtents[0]) << " " << Number(tr.halfExtents[1]) << " " << Number(tr.halfExtents[2]) << " "
              << static_cast<int>(tr.action) << " " << tr.once << " " << Quote(tr.target) << " " << Quote(tr.message) << "\n";
        }
        o << "end\n";
    }

    std::string SceneSerializer::ToText(const Scene& scene)
    {
        std::ostringstream o;
        const SceneEnvironment& env = scene.environment;
        o << "NebulaScene " << FormatVersion << "\n";
        o << "name " << Quote(scene.name) << "\n";
        o << "environment\n";
        o << "  background " << Number(env.background[0]) << " " << Number(env.background[1]) << " " << Number(env.background[2]) << "\n";
        o << "  grid " << env.showGrid << " " << Number(env.gridHeight) << " " << env.gridFollowsCamera << " " << env.showSelectionAxes << "\n";
        o << "  mode " << ModeKey(env.mode) << "\n";
        o << "  gravity " << Number(env.gravity[0]) << " " << Number(env.gravity[1]) << " " << Number(env.gravity[2]) << "\n";
        o << "  mutualGravity " << env.mutualGravity << "\n";
        o << "  time " << Number(env.fixedTimeStep) << " " << Number(env.timeScale) << " " << env.maxSubSteps << "\n";
        o << "  restitution " << Number(env.restitution) << "\n";
        o << "  sun " << Number(env.sunAzimuthDeg) << " " << Number(env.sunElevationDeg) << " " << Number(env.sunColor[0]) << " "
          << Number(env.sunColor[1]) << " " << Number(env.sunColor[2]) << " " << Number(env.sunIntensity) << "\n";
        o << "  shadows " << env.shadows << " " << env.shadowMapSize << " " << Number(env.shadowDistance) << "\n";
        o << "  ambient " << Number(env.skyColor[0]) << " " << Number(env.skyColor[1]) << " " << Number(env.skyColor[2]) << " "
          << Number(env.groundColor[0]) << " " << Number(env.groundColor[1]) << " " << Number(env.groundColor[2]) << " "
          << Number(env.ambientIntensity) << "\n";
        if (env.planetshine > 0.0f) o << "  planetshine " << Number(env.planetshine) << "\n";
        o << "  fog " << Number(env.fogDensity) << " " << Number(env.fogColor[0]) << " " << Number(env.fogColor[1]) << " " << Number(env.fogColor[2]) << "\n";
        o << "  stars " << env.stars << " " << Number(env.starExposureEV) << " " << Number(env.starPoleRaDeg) << " " << Number(env.starPoleDecDeg) << " "
          << Number(env.starLatitudeDeg) << " " << Number(env.starLocalAngleDeg) << " " << QuoteText(env.starCatalog) << "\n";
        if (!env.starBackground.empty())
            o << "  skybackground " << QuoteText(env.starBackground) << " " << Number(env.starBackgroundNcpMag) << "\n";
        if (env.autoExposure) o << "  autoExposure " << Number(env.exposureKey) << "\n";
        if (env.exposureCompensationEV != 0.0f) o << "  exposureCompensation " << Number(env.exposureCompensationEV) << "\n";
        if (env.sunIlluminanceLux > 0.0f) o << "  sunIlluminance " << Number(env.sunIlluminanceLux) << "\n";
        if (env.exposureCenterWeighted || env.exposureLowPercent != 0.0f || env.exposureHighPercent != 1.0f)
            o << "  exposureMetering " << (env.exposureCenterWeighted ? 1 : 0) << " " << Number(env.exposureCenterSigma) << " "
              << Number(env.exposureLowPercent) << " " << Number(env.exposureHighPercent) << "\n";
        if (!env.gravityFrame.empty()) o << "  gravityFrame " << QuoteText(env.gravityFrame) << "\n";
        if (!env.encounter.empty()) o << "  encounter " << QuoteText(env.encounter) << "\n";
        for (const std::string& name : env.debrisTemplates) o << "  debrisTemplate " << QuoteText(name) << "\n";
        if (env.celestialFrame)
        {
            o << "  celestialFrame " << Number(env.epochJd) << " " << Number(env.siteLatitudeDeg) << " " << Number(env.siteLongitudeDeg);
            if (env.frameBody != 4 || !env.frameRotating) o << " " << env.frameBody << " " << (env.frameRotating ? 1 : 0);   // eski biçimle uyumlu
            o << "\n";
        }
        if (!env.ephemeris.empty()) o << "  ephemeris " << QuoteText(env.ephemeris) << "\n";
        if (env.oblateness) o << "  oblateness 1\n";
        if (env.gravityBackend != ComputeBackend::Cpu) o << "  gravityBackend " << ComputeBackendName(env.gravityBackend) << "\n";
        o << "  orbitPlane " << Number(env.orbitPlaneNormal[0]) << " " << Number(env.orbitPlaneNormal[1]) << " " << Number(env.orbitPlaneNormal[2]) << "\n";
        o << "  gameSolver " << env.solverIterations << " " << Number(env.baumgarte) << " " << Number(env.penetrationSlop) << " "
          << Number(env.restitutionThreshold) << "\n";
        o << "end\n";

        for (const Entity& e : scene.Entities()) WriteEntity(o, e);
        return o.str();
    }

    bool SceneSerializer::ReadEntityLine(Entity& e, const std::string& key, std::istringstream& in)
    {
        bool ok = true;
        if (key == "active") ok = static_cast<bool>(in >> e.active);
        else if (key == "transform")
        {
            TransformComponent& t = e.transform;
            ok = static_cast<bool>(in >> t.position.x >> t.position.y >> t.position.z >> t.rotationDeg.x >> t.rotationDeg.y >> t.rotationDeg.z
                >> t.scale.x >> t.scale.y >> t.scale.z);
        }
        else if (key == "mesh")
        {
            MeshRendererComponent mr;
            ok = ReadQuoted(in, mr.mesh) && static_cast<bool>(in >> mr.visible);
            e.meshRenderer = mr;
        }
        else if (key == "color" && e.meshRenderer)
        {
            MeshRendererComponent& mr = *e.meshRenderer;
            ok = static_cast<bool>(in >> mr.color[0] >> mr.color[1] >> mr.color[2]);
            mr.useColor = true;
            // Malzemesiz eski dosyalar: nesne rengi PBR taban rengine taşınır ("material" satırı gelirse üzerine yazar).
            for (int k = 0; k < 3; ++k) mr.material.baseColor[k] = mr.color[k];
        }
        else if (key == "material" && e.meshRenderer)
        {
            SurfaceMaterial& m = e.meshRenderer->material;
            ok = static_cast<bool>(in >> m.baseColor[0] >> m.baseColor[1] >> m.baseColor[2] >> m.baseColor[3] >> m.metallic >> m.roughness
                >> m.emissive[0] >> m.emissive[1] >> m.emissive[2] >> m.emissiveStrength >> m.normalScale >> m.occlusionStrength >> m.uvScale
                >> m.alphaCutoff >> m.doubleSided);
        }
        else if (key == "blend" && e.meshRenderer) ok = static_cast<bool>(in >> e.meshRenderer->material.blend);
        else if (key == "maps" && e.meshRenderer)
        {
            SurfaceMaterial& m = e.meshRenderer->material;
            ok = ReadQuoted(in, m.baseColorMap) && ReadQuoted(in, m.metallicRoughnessMap) && ReadQuoted(in, m.normalMap) &&
                ReadQuoted(in, m.occlusionMap) && ReadQuoted(in, m.emissiveMap);
        }
        else if (key == "imagery" && e.meshRenderer) ok = ReadQuoted(in, e.meshRenderer->material.imagery);
        else if (key == "nightimagery" && e.meshRenderer) ok = ReadQuoted(in, e.meshRenderer->material.nightImagery);
        else if (key == "surfacedetail" && e.meshRenderer)
        {
            SurfaceMaterial& m = e.meshRenderer->material;
            ok = ReadQuoted(in, m.detailMap) && static_cast<bool>(in >> m.detailTile >> m.detailStrength) && m.detailTile > 0.0f;
        }
        else if (key == "rockfield")
        {
            RockFieldComponent r;
            ok = static_cast<bool>(in >> r.seed >> r.coverage >> r.minDiameter >> r.maxDiameter) && r.coverage >= 0.0 && r.coverage < 1.0 &&
                r.minDiameter > 0.0 && r.maxDiameter > r.minDiameter;
            if (ok) e.rockField = r;
        }
        else if (key == "rockmesh" && e.rockField)
        {
            std::string mesh;
            ok = ReadQuoted(in, mesh);
            if (ok) e.rockField->meshes.push_back(mesh);
        }
        else if (key == "rockclear" && e.rockField)
        {
            RockFieldComponent::Clearing c;
            ok = static_cast<bool>(in >> c.direction[0] >> c.direction[1] >> c.direction[2] >> c.radius);
            const double l = std::sqrt(c.direction[0] * c.direction[0] + c.direction[1] * c.direction[1] + c.direction[2] * c.direction[2]);
            ok = ok && l > 0.0 && c.radius >= 0.0;
            if (ok) { for (double& v : c.direction) v /= l; e.rockField->clearings.push_back(c); }
        }
        else if (key == "modelMaterials" && e.meshRenderer) ok = static_cast<bool>(in >> e.meshRenderer->useModelMaterials);
        else if (key == "shadows" && e.meshRenderer) ok = static_cast<bool>(in >> e.meshRenderer->castShadows >> e.meshRenderer->receiveShadows);
        else if (key == "emissivescale" && e.meshRenderer) ok = static_cast<bool>(in >> e.meshRenderer->emissiveScale);
        else if (key == "light")
        {
            LightComponent l;
            ok = static_cast<bool>(in >> l.color[0] >> l.color[1] >> l.color[2] >> l.intensity >> l.range >> l.enabled);
            e.light = l;
        }
        else if (key == "lightblink" && e.light) ok = static_cast<bool>(in >> e.light->blinkPeriod >> e.light->blinkOn >> e.light->blinkPhase);
        else if (key == "lightcycle" && e.light) ok = static_cast<bool>(in >> e.light->cyclePeriod >> e.light->cyclePhase);
        else if (key == "drag" && e.rigidBody) ok = static_cast<bool>(in >> e.rigidBody->drag);
        else if (key == "player")
        {
            PlayerControllerComponent pc;
            ok = static_cast<bool>(in >> pc.moveForce >> pc.jumpImpulse >> pc.respawnHeight >> pc.cameraFollows >> pc.enabled);
            e.playerController = pc;
        }
        else if (key == "script")
        {
            ScriptComponent sc;
            ok = ReadQuoted(in, sc.className) && static_cast<bool>(in >> sc.enabled);
            e.script = sc;
        }
        else if (key == "physmat")
        {
            PhysicsMaterialComponent pm;
            ok = ReadQuoted(in, pm.material) && static_cast<bool>(in >> pm.massFromVolume);
            e.physicsMaterial = pm;
        }
        else if (key == "trigger")
        {
            TriggerComponent t;
            int action = 0;
            ok = static_cast<bool>(in >> t.halfExtents[0] >> t.halfExtents[1] >> t.halfExtents[2] >> action >> t.once) &&
                ReadQuoted(in, t.target) && ReadQuoted(in, t.message);
            t.action = action >= 0 && action < static_cast<int>(TriggerAction::Count) ? static_cast<TriggerAction>(action) : TriggerAction::None;
            e.trigger = t;
        }
        else if (key == "pickup")
        {
            PickupComponent pk;
            ok = static_cast<bool>(in >> pk.value >> pk.radius);
            e.pickup = pk;
        }
        else if (key == "rigidbody")
        {
            RigidBodyComponent rb;
            ok = static_cast<bool>(in >> rb.mass >> rb.velocity[0] >> rb.velocity[1] >> rb.velocity[2] >> rb.simPosition[0] >> rb.simPosition[1]
                >> rb.simPosition[2] >> rb.useGravity >> rb.mutualGravity >> rb.kinematic);
            // Fizik, Transform değişmediği sürece double konumdan devam eder.
            rb.writtenPosition = e.transform.position;
            rb.simSynced = true;
            e.rigidBody = rb;
        }
        else if (key == "collider")
        {
            ColliderComponent c;
            std::string shape;
            ok = static_cast<bool>(in >> shape >> c.radius >> c.restitution >> c.friction);
            c.shape = shape == "Plane" ? ColliderShape::Plane : ColliderShape::Sphere;
            e.collider = c;
        }
        else if (key == "pad")
        {
            TerrainPad p;
            ok = static_cast<bool>(in >> p.direction[0] >> p.direction[1] >> p.direction[2] >> p.radius >> p.blend >> p.height) && e.collider.has_value();
            if (ok)
            {
                const double l = std::sqrt(p.direction[0] * p.direction[0] + p.direction[1] * p.direction[1] + p.direction[2] * p.direction[2]);
                ok = l > 0.0 && p.radius >= 0.0 && p.blend >= 0.0;
                if (ok) { for (double& v : p.direction) v /= l; e.collider->pads.push_back(p); }
            }
        }
        else if (key == "crater")
        {
            CraterFeature k;
            ok = static_cast<bool>(in >> k.direction[0] >> k.direction[1] >> k.direction[2] >> k.radius) && e.collider.has_value();
            if (ok)
            {
                const double l = std::sqrt(k.direction[0] * k.direction[0] + k.direction[1] * k.direction[1] + k.direction[2] * k.direction[2]);
                ok = l > 0.0 && k.radius > 0.0;
                if (ok) { for (double& v : k.direction) v /= l; e.collider->craters.push_back(k); }
            }
        }
        else if (key == "relief")
        {
            ColliderComponent* c = e.collider ? &*e.collider : nullptr;
            std::string path;
            double base = 0.0, scale = 1.0, frame[9];
            ok = c && static_cast<bool>(in >> path >> base >> scale);
            for (int k = 0; ok && k < 9; ++k) ok = static_cast<bool>(in >> frame[k]);
            if (ok)
            {
                c->reliefMap = path;
                c->reliefBase = base;
                c->reliefScale = scale;
                std::copy(frame, frame + 9, c->reliefFrame);
            }
        }
        else if (key == "reliefpatch")
        {
            std::string path;
            double window[4], blend = 0.0;
            ok = e.collider.has_value() && static_cast<bool>(in >> path);
            for (int k = 0; ok && k < 4; ++k) ok = static_cast<bool>(in >> window[k]);
            ok = ok && static_cast<bool>(in >> blend);
            if (ok)
            {
                e.collider->reliefPatch = path;
                std::copy(window, window + 4, e.collider->reliefPatchWindow);
                e.collider->reliefPatchBlend = blend;
            }
        }
        else if (key == "rotator")
        {
            RotatorComponent r;
            ok = static_cast<bool>(in >> r.degreesPerSecond.x >> r.degreesPerSecond.y >> r.degreesPerSecond.z >> r.enabled);
            e.rotator = r;
        }
        else if (key == "marker")
        {
            MarkerComponent m;
            ok = ReadQuotedText(in, m.label) && static_cast<bool>(in >> m.color[0] >> m.color[1] >> m.color[2] >> m.bodyRadius >> m.showDistance);
            e.marker = m;
        }
        else if (key == "celestial")
        {
            CelestialBodyComponent c;
            ok = static_cast<bool>(in >> c.body >> c.parent >> c.semiMajorAxis >> c.eccentricity >> c.inclinationDeg >> c.raanDeg
                >> c.argPeriapsisDeg >> c.meanAnomalyDeg);
            e.celestial = c;
        }
        else if (key == "combat")
        {
            CombatComponent c;
            ok = static_cast<bool>(in >> c.team >> c.hullMax >> c.absorptivity);
            if (ok) e.combat = std::move(c);
        }
        else if (key == "hitbox" && e.combat)
        {
            HitBox h;
            ok = static_cast<bool>(in >> h.center[0] >> h.center[1] >> h.center[2] >> h.half[0] >> h.half[1] >> h.half[2]);
            if (ok) e.combat->hitboxes.push_back(h);
        }
        else if (key == "weapon" && e.combat)
        {
            WeaponSpec w;
            std::string kind;
            ok = static_cast<bool>(in >> kind) && ParseWeaponKind(kind, w.kind) && ReadQuoted(in, w.name) &&
                static_cast<bool>(in >> w.mount[0] >> w.mount[1] >> w.mount[2] >> w.axis[0] >> w.axis[1] >> w.axis[2] >> w.ammo >> w.interval
                    >> w.range >> w.projectileMass >> w.muzzleSpeed >> w.projectileLife >> w.laserPower >> w.wavelength >> w.beamWaist
                    >> w.beamQuality >> w.efficiency >> w.heatCapacity >> w.radiatorArea >> w.emissivity >> w.temperatureLimit >> w.thrust
                    >> w.deltaV >> w.navigationGain >> w.closingSpeed >> w.netRadius >> w.netDeployTime >> w.netMaxSpeed >> w.deorbitThrust
                    >> w.deorbitDeltaV);
            if (ok && !(in >> w.gimbalDeg)) w.gimbalDeg = 0.0;   // isteğe bağlı (eski dosyalarda yok)
            if (ok) e.combat->weapons.push_back(std::move(w));
        }
        else if (key == "weaponfx" && e.combat && !e.combat->weapons.empty())
        {
            WeaponSpec& w = e.combat->weapons.back();
            ok = static_cast<bool>(in >> w.energyCost >> w.blastRadius >> w.blastEnergy >> w.stunTime >> w.salvo >> w.salvoDelay);
        }
        else if (key == "defense" && e.combat)
        {
            CombatComponent& c = *e.combat;
            ok = static_cast<bool>(in >> c.shieldMax >> c.shieldRegen >> c.shieldDelay >> c.energyMax >> c.energyRegen);
        }
        else if (key == "ability" && e.combat)
        {
            std::string name;
            AbilityKind kind = AbilityKind::Absorber;
            AbilitySpec a;
            ok = static_cast<bool>(in >> name) && ParseAbilityKind(name, kind)
                && static_cast<bool>(in >> a.energyCost >> a.cooldown >> a.duration >> a.radius >> a.strength);
            a.available = true;
            if (ok) e.combat->abilities[static_cast<int>(kind)] = a;
        }
        else if (key == "combatrank" && e.combat)
            ok = static_cast<bool>(in >> e.combat->rank >> e.combat->aiSpeed >> e.combat->jamRadius);
        else if (key == "autonomy" && e.combat)
        {
            std::string mode;
            ok = static_cast<bool>(in >> mode) && ParseCombatAutonomy(mode, e.combat->autonomy) && ReadQuoted(in, e.combat->autonomyTarget)
                && static_cast<bool>(in >> e.combat->standoff);
        }
        else if (key == "trail")
        {
            TrailComponent tr;
            ok = static_cast<bool>(in >> tr.maxPoints >> tr.minSpacing >> tr.color[0] >> tr.color[1] >> tr.color[2] >> tr.color[3]);
            // İsteğe bağlı: eğrilik toleransı ve referans nesne adı
            float tolerance = 0.0f;
            if (ok && in >> tolerance)
            {
                tr.curveTolerance = tolerance;
                ok = ReadQuotedText(in, tr.reference);
            }
            e.trail = tr;
        }
        else if (key == "orbitline")
        {
            OrbitLineComponent ol;
            ok = static_cast<bool>(in >> ol.color[0] >> ol.color[1] >> ol.color[2] >> ol.color[3] >> ol.segments);
            double tunnelHalfWidth = 0.0;
            if (ok && in >> tunnelHalfWidth) ol.tunnelHalfWidth = tunnelHalfWidth; // eski sahnelerde alan yoktur.
            e.orbitLine = ol;
        }
        else if (key == "atmosphere")
        {
            AtmosphereComponent a;
            ok = static_cast<bool>(in >> a.equatorialRadius >> a.polarRadius >> a.height >> a.rayleigh[0] >> a.rayleigh[1] >> a.rayleigh[2]
                >> a.rayleighHeight >> a.mieScattering >> a.mieExtinction >> a.mieHeight >> a.mieG);
            e.atmosphere = a;
        }
        else if (key == "clouds" && e.atmosphere)
        {
            AtmosphereComponent& a = *e.atmosphere;
            ok = ReadQuoted(in, a.cloudMap) && static_cast<bool>(in >> a.cloudAltitude >> a.cloudAlbedo);
        }
        else if (key == "cockpit")
        {
            CockpitComponent c;
            ok = static_cast<bool>(in >> c.eye[0] >> c.eye[1] >> c.eye[2] >> c.forward[0] >> c.forward[1] >> c.forward[2]
                >> c.up[0] >> c.up[1] >> c.up[2] >> c.fovDeg);
            e.cockpit = c;
        }
        else if (key == "cabin")
        {
            CabinComponent c;
            ok = static_cast<bool>(in >> c.floor >> c.eyeHeight >> c.lightMode) && c.lightMode >= 0 && c.lightMode < static_cast<int>(CabinLightMode::Count);
            if (ok) e.cabin = c;
        }
        else if (key == "cabinseat" && e.cabin)
        {
            CabinSeat s;
            ok = ReadQuoted(in, s.name) && static_cast<bool>(in >> s.eye[0] >> s.eye[1] >> s.eye[2] >> s.yawDeg >> s.stand[0] >> s.stand[1]);
            if (ok) e.cabin->seats.push_back(s);
        }
        else if (key == "cabinarea" && e.cabin)
        {
            CabinArea a;
            ok = static_cast<bool>(in >> a.min[0] >> a.min[1] >> a.max[0] >> a.max[1]) && a.min[0] <= a.max[0] && a.min[1] <= a.max[1];
            if (ok) e.cabin->areas.push_back(a);
        }
        else if (key == "cabinconsole" && e.cabin)
        {
            size_t seat = 0;
            float fov = 0.0f;
            ok = static_cast<bool>(in >> seat >> fov) && seat < e.cabin->seats.size() && fov > 5.0f && fov < 120.0f;
            if (ok) e.cabin->seats[seat].consoleFovDeg = fov;
        }
        else if (key == "cabinroom" && e.cabin)
        {
            CabinComponent& c = *e.cabin;
            for (float& x : c.roomMin) ok = ok && static_cast<bool>(in >> x);
            for (float& x : c.roomMax) ok = ok && static_cast<bool>(in >> x);
            for (int k = 0; k < 3; ++k) ok = ok && c.roomMin[k] < c.roomMax[k];
            float corner = 0.0f;
            c.roomCorner = ok && in >> corner && corner > 0.0f ? corner : 0.0f;   // isteğe bağlı
            if (!ok) for (int k = 0; k < 3; ++k) c.roomMin[k] = c.roomMax[k] = 0.0f;
        }
        else if (key == "crewpart")
        {
            CrewPartComponent p;
            std::string part;
            ok = ReadQuoted(in, p.vehicle) && static_cast<bool>(in >> part) && BodyPartFromName(part, p.part);
            if (ok) e.crewPart = p;
        }
        else if (key == "vehicle")
        {
            VehicleComponent vc;
            VehicleSpec& v = vc.spec;
            int autoStage = 0;
            ok = static_cast<bool>(in >> v.dryMass >> v.fuel >> v.thrust >> v.isp >> v.radius >> v.height >> v.translateThrust
                >> v.maxTorque >> v.maxRate >> v.rcsThruster >> v.rcsIsp >> autoStage);
            v.autoStage = autoStage != 0;
            if (ok) e.vehicle = std::move(vc);
        }
        else if (key == "stage" && e.vehicle)
        {
            StageSpec st;
            ok = ReadQuoted(in, st.entity) && static_cast<bool>(in >> st.dryMass >> st.fuel >> st.thrust >> st.isp >> st.offset >> st.length);
            // İsteğe bağlı: deniz seviyesi itkisi, paralel, birlikte ayrılır, yan konum (X, Z), denetim torku.
            int parallel = 0, withNext = 0;
            if (ok && in >> st.seaLevelThrust >> parallel >> withNext >> st.side[0] >> st.side[1] >> st.controlTorque)
            {
                st.parallel = parallel != 0;
                st.withNext = withNext != 0;
                if (!(in >> st.thrustEnd)) st.thrustEnd = 0.0;
            }
            if (ok) e.vehicle->spec.stages.push_back(st);
        }
        else if (key == "stagesep" && e.vehicle && !e.vehicle->spec.stages.empty())
        {
            // Son katın ayrılma ve serbest uçuş değerleri (VehicleDynamics.h StageSpec).
            StageSpec& st = e.vehicle->spec.stages.back();
            ok = static_cast<bool>(in >> st.sepThrust >> st.sepDuration >> st.sepTilt >> st.sepPoint >> st.sepArm >> st.bodyLength
                >> st.bodyDiameter >> st.noseLength >> st.axialCd >> st.crossflowCd);
        }
        else if (key == "stageinertia" && e.vehicle && !e.vehicle->spec.stages.empty())
        {
            double* t = e.vehicle->spec.stages.back().inertia;
            ok = static_cast<bool>(in >> t[0] >> t[1] >> t[2] >> t[3] >> t[4] >> t[5]);
        }
        else if (key == "stagelabel" && e.vehicle && !e.vehicle->spec.stages.empty())
            ok = ReadQuoted(in, e.vehicle->spec.stages.back().label);
        else if (key == "stagestacklabel" && e.vehicle && !e.vehicle->spec.stages.empty())
            ok = ReadQuoted(in, e.vehicle->spec.stages.back().stackLabel);
        else if (key == "stageafter" && e.vehicle && !e.vehicle->spec.stages.empty())
        {
            VehicleConfiguration c;
            int sunTail = 0;
            in >> c.radius >> c.height >> c.maxRate >> sunTail;
            for (double& x : c.holdDeadband) in >> x;
            in >> c.holdRateDeadband;
            for (double& x : c.chaseForward) in >> x;
            for (double& x : c.chaseUp) in >> x;
            ok = static_cast<bool>(in >> c.chasePitchDeg >> c.chaseSideDeg) && c.radius > 0.0 && c.height > 0.0 && c.maxRate > 0.0;
            c.coastSunTail = sunTail != 0;
            if (ok) e.vehicle->spec.stages.back().after = c;
        }
        else if (key == "stagesepspring" && e.vehicle && !e.vehicle->spec.stages.empty())
        {
            int v = 0;
            ok = static_cast<bool>(in >> v);
            e.vehicle->spec.stages.back().sepSpring = v != 0;
        }
        else if (key == "stagejettison" && e.vehicle && !e.vehicle->spec.stages.empty())
            ok = static_cast<bool>(in >> e.vehicle->spec.stages.back().jettisonTime);
        else if ((key == "stagehull" && e.vehicle && !e.vehicle->spec.stages.empty()) || (key == "hull" && e.vehicle))
        {
            HullCapsule c;
            ok = static_cast<bool>(in >> c.y0 >> c.y1 >> c.radius);
            if (ok && !(in >> c.x >> c.z)) c.x = c.z = 0.0;
            if (ok) (key == "hull" ? e.vehicle->spec.hull : e.vehicle->spec.stages.back().hull).push_back(c);
        }
        else if (key == "stageengine" && e.vehicle && !e.vehicle->spec.stages.empty())
        {
            EngineMount m;
            ok = static_cast<bool>(in >> m.position[0] >> m.position[1] >> m.position[2] >> m.maxAngle[0] >> m.maxAngle[1] >> m.maxRate
                >> m.exitDistance);
            if (ok) e.vehicle->spec.stages.back().engines.push_back(m);
        }
        else if (key == "aero" && e.vehicle)
        {
            ok = static_cast<bool>(in >> e.vehicle->spec.dragArea);
        }
        else if (key == "entryprogram" && e.vehicle)
        {
            EntryProgram p;
            ok = static_cast<bool>(in >> p.interfaceAltitude >> p.referenceRadius >> p.targetFpaDeg >> p.correctionTime >> p.separationLead
                >> p.raiseLead >> p.raiseThresholdDeg >> p.leadTime);
            if (ok) e.vehicle->entry = p;
        }
        else if (key == "rcstorque" && e.vehicle)
        {
            double* limit = e.vehicle->spec.rcsTorqueLimit;
            ok = static_cast<bool>(in >> limit[0] >> limit[1] >> limit[2]) && limit[0] >= 0.0 && limit[1] >= 0.0 && limit[2] >= 0.0;
        }
        else if (key == "coast" && e.vehicle)
        {
            VehicleSpec& v = e.vehicle->spec;
            int sunTail = 0;
            ok = static_cast<bool>(in >> sunTail >> v.holdDeadband[0] >> v.holdDeadband[1] >> v.holdDeadband[2] >> v.holdRateDeadband);
            v.coastSunTail = sunTail != 0;
        }
        else if (key == "apsisprogram" && e.vehicle)
        {
            ManeuverProgram m = e.vehicle->maneuvers.value_or(ManeuverProgram{});
            int separate = 0;
            ok = static_cast<bool>(in >> separate >> m.separationDelay >> m.leadTime >> m.referenceRadius);
            m.separateAtEnd = separate != 0;
            if (ok) e.vehicle->maneuvers = m;
        }
        else if (key == "apsisburn" && e.vehicle)
        {
            std::string where;
            ApsisBurn b;
            ok = static_cast<bool>(in >> where >> b.targetAltitude) && (where == "apo" || where == "peri");
            b.atApoapsis = where == "apo";
            if (ok)
            {
                if (!e.vehicle->maneuvers) e.vehicle->maneuvers = ManeuverProgram{};
                e.vehicle->maneuvers->burns.push_back(b);
            }
        }
        else if (key == "flybycorrection" && e.vehicle)
        {
            ApsisBurn b;
            ok = static_cast<bool>(in >> b.atTime >> b.flybyBody >> b.targetAltitude >> b.returnPeriapsisAltitude) && b.atTime >= 0.0
                && b.flybyBody >= 0 && b.flybyBody < VehicleObservation::BodyCount;
            if (ok)
            {
                if (!e.vehicle->maneuvers) e.vehicle->maneuvers = ManeuverProgram{};
                e.vehicle->maneuvers->burns.push_back(b);
            }
        }
        else if (key == "flybyburn" && e.vehicle)
        {
            std::string where;
            ApsisBurn b;
            int freeReturn = 1;
            ok = static_cast<bool>(in >> where >> b.flybyBody >> b.targetAltitude >> freeReturn) && (where == "apo" || where == "peri")
                && b.flybyBody >= 0 && b.flybyBody < VehicleObservation::BodyCount;
            b.atApoapsis = where == "apo";
            b.freeReturn = freeReturn != 0;
            if (ok)
            {
                if (!e.vehicle->maneuvers) e.vehicle->maneuvers = ManeuverProgram{};
                e.vehicle->maneuvers->burns.push_back(b);
            }
        }
        else if (key == "ascent" && e.vehicle)
        {
            AscentProgram a;
            ok = static_cast<bool>(in >> a.perigeeAltitude >> a.apogeeAltitude >> a.cutoffAltitude >> a.azimuthDeg >> a.verticalTime
                >> a.pitchKickDeg >> a.pitchKickDuration >> a.jettisonTime >> a.separationDelay >> a.referenceRadius);
            if (ok) e.vehicle->ascent = a;
        }
        else if (key == "attitudehold" && e.vehicle)
        {
            std::string kind;
            ok = static_cast<bool>(in >> kind);
            e.vehicle->holdLvlh = kind == "lvlh";
        }
        else if (key == "chase")
        {
            ok = e.vehicle.has_value();
            if (ok)
            {
                VehicleComponent& v = *e.vehicle;
                ok = static_cast<bool>(in >> v.chaseForward[0] >> v.chaseForward[1] >> v.chaseForward[2]
                    >> v.chaseUp[0] >> v.chaseUp[1] >> v.chaseUp[2] >> v.chasePitchDeg);
                if (ok && !(in >> v.chaseSideDeg)) { v.chaseSideDeg = 0.0f; in.clear(); }
                v.chaseAxes = ok;
            }
        }
        else if (key == "hud")
        {
            // hud left a,b right c,d   ("-": boş)
            std::string side, names;
            ok = e.vehicle.has_value();
            while (ok && in >> side >> names)
            {
                std::vector<std::string>* target = side == "left" ? &e.vehicle->hudLeft : (side == "right" ? &e.vehicle->hudRight : nullptr);
                if (!target) { ok = false; break; }
                target->clear();
                size_t start = 0;
                while (names != "-" && start <= names.size())
                {
                    const size_t comma = names.find(',', start);
                    const std::string item = names.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
                    if (!item.empty()) target->push_back(item);
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            }
        }
        else if (key == "dockport")
        {
            DockingPortComponent d;
            ok = static_cast<bool>(in >> d.position[0] >> d.position[1] >> d.position[2] >> d.axis[0] >> d.axis[1] >> d.axis[2]);
            if (ok) e.dockingPort = d;
        }
        else if (key == "thruster")
        {
            ThrusterComponent t;
            ok = ReadQuoted(in, t.vehicle) && static_cast<bool>(in >> t.mount[0] >> t.mount[1] >> t.mount[2] >> t.direction[0]
                >> t.direction[1] >> t.direction[2] >> t.radius >> t.length >> t.minLength >> t.group);
            // Kütle merkezi sonradan eklendi: eski sahnelerde yoksa (0, 0, 0).
            float pv[3];
            if (ok && in >> pv[0] >> pv[1] >> pv[2])
            {
                for (int k = 0; k < 3; ++k) t.pivot[k] = pv[k];
                float smoke = 0.0f;
                if (in >> smoke) t.smoke = smoke;   // isteğe bağlı: egzoz dumanı
            }
            e.thruster = t;
        }
        else if (key == "appendage")
        {
            AppendageComponent a;
            ok = ReadQuoted(in, a.parent) && static_cast<bool>(in >> a.pivot[0] >> a.pivot[1] >> a.pivot[2] >> a.mountDeg[0] >> a.mountDeg[1]
                >> a.mountDeg[2] >> a.axis[0] >> a.axis[1]
                >> a.axis[2] >> a.stowedDeg >> a.deployedDeg >> a.deployStart >> a.deployDuration);
            if (ok) e.appendage = a;
        }
        else if (key == "appendagemass")
        {
            ok = e.appendage.has_value();
            if (ok)
            {
                AppendageComponent& a = *e.appendage;
                ok = static_cast<bool>(in >> a.mass >> a.com[0] >> a.com[1] >> a.com[2] >> a.inertia[0] >> a.inertia[1] >> a.inertia[2]);
            }
        }
        else if (key == "appendagetrack")
        {
            ok = e.appendage.has_value();
            if (ok)
            {
                AppendageComponent& a = *e.appendage;
                ok = static_cast<bool>(in >> a.trackAxis[0] >> a.trackAxis[1] >> a.trackAxis[2] >> a.normal[0] >> a.normal[1] >> a.normal[2]
                    >> a.trackRateDeg);
                a.trackSun = ok;
            }
        }
        else if (key == "thrusterforce")
        {
            float f = 0.0f, k = 0.0f;
            ok = e.thruster.has_value() && static_cast<bool>(in >> f >> k);
            if (ok) { e.thruster->thrust = f; e.thruster->reactionTorque = k; }
        }
        else if (key == "thrusterplume")
        {
            ThrusterComponent::Plume pl;
            ok = e.thruster.has_value() && static_cast<bool>(in >> pl.chamberPressure >> pl.areaRatio >> pl.gamma >> pl.luminance
                >> pl.color[0] >> pl.color[1] >> pl.color[2] >> pl.opticalDepth >> pl.diamonds
                >> pl.diamondColor[0] >> pl.diamondColor[1] >> pl.diamondColor[2]);
            if (ok) { pl.enabled = true; e.thruster->plume = pl; }
        }
        return ok;
    }

    bool SceneSerializer::FromText(Scene& scene, const std::string& text, std::string* error)
    {
        auto fail = [&](const std::string& message, int line) {
            if (error) *error = "Satır " + std::to_string(line) + ": " + message;
            return false;
        };

        std::istringstream file(text);
        std::string line;
        int lineNumber = 0;
        if (!std::getline(file, line)) return fail("dosya boş", 0);
        ++lineNumber;
        {
            std::istringstream in(line);
            std::string magic;
            int version = 0;
            in >> magic >> version;
            if (magic != "NebulaScene") return fail("NebulaScene başlığı yok", lineNumber);
            if (version > FormatVersion) return fail("dosya daha yeni bir sürümle yazılmış (" + std::to_string(version) + ")", lineNumber);
        }

        Scene loaded;
        Entity* current = nullptr;
        bool inEnvironment = false;
        SceneEnvironment& env = loaded.environment;
        while (std::getline(file, line))
        {
            ++lineNumber;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::istringstream in(line);
            std::string key;
            if (!(in >> key)) continue;

            if (key == "end") { current = nullptr; inEnvironment = false; continue; }
            if (key == "name" && !current && !inEnvironment)
            {
                if (!ReadQuoted(in, loaded.name)) return fail("sahne adı okunamadı", lineNumber);
                continue;
            }
            if (key == "environment") { inEnvironment = true; continue; }
            if (key == "entity")
            {
                std::string name;
                if (!ReadQuoted(in, name)) return fail("nesne adı okunamadı", lineNumber);
                EntityId id = InvalidEntity;
                if (!(in >> id)) id = InvalidEntity; // eski dosyalarda kimlik yok: yeni atanır
                current = &loaded.CreateEntityWithId(name, id);
                continue;
            }

            bool ok = true;
            if (inEnvironment)
            {
                if (key == "background") ok = static_cast<bool>(in >> env.background[0] >> env.background[1] >> env.background[2]);
                else if (key == "grid") ok = static_cast<bool>(in >> env.showGrid >> env.gridHeight >> env.gridFollowsCamera >> env.showSelectionAxes);
                else if (key == "mode") { std::string m; ok = static_cast<bool>(in >> m); env.mode = m == "Game" ? SimulationMode::Game : SimulationMode::Physics; }
                else if (key == "gravity") ok = static_cast<bool>(in >> env.gravity[0] >> env.gravity[1] >> env.gravity[2]);
                else if (key == "mutualGravity") ok = static_cast<bool>(in >> env.mutualGravity);
                else if (key == "time") ok = static_cast<bool>(in >> env.fixedTimeStep >> env.timeScale >> env.maxSubSteps);
                else if (key == "restitution") ok = static_cast<bool>(in >> env.restitution);
                else if (key == "sun") ok = static_cast<bool>(in >> env.sunAzimuthDeg >> env.sunElevationDeg >> env.sunColor[0] >> env.sunColor[1] >> env.sunColor[2] >> env.sunIntensity);
                else if (key == "shadows") ok = static_cast<bool>(in >> env.shadows >> env.shadowMapSize >> env.shadowDistance);
                else if (key == "ambient") ok = static_cast<bool>(in >> env.skyColor[0] >> env.skyColor[1] >> env.skyColor[2] >> env.groundColor[0] >> env.groundColor[1]
                    >> env.groundColor[2] >> env.ambientIntensity);
                else if (key == "planetshine") ok = static_cast<bool>(in >> env.planetshine);
                else if (key == "fog") ok = static_cast<bool>(in >> env.fogDensity >> env.fogColor[0] >> env.fogColor[1] >> env.fogColor[2]);
                else if (key == "stars")
                {
                    ok = static_cast<bool>(in >> env.stars >> env.starExposureEV >> env.starPoleRaDeg >> env.starPoleDecDeg >> env.starLatitudeDeg >> env.starLocalAngleDeg);
                    ok = ok && ReadQuotedText(in, env.starCatalog);
                }
                else if (key == "skybackground")
                {
                    ok = ReadQuotedText(in, env.starBackground) && static_cast<bool>(in >> env.starBackgroundNcpMag);
                }
                else if (key == "autoExposure") { env.autoExposure = true; ok = static_cast<bool>(in >> env.exposureKey); }
                else if (key == "exposureCompensation") ok = static_cast<bool>(in >> env.exposureCompensationEV);
                else if (key == "sunIlluminance") ok = static_cast<bool>(in >> env.sunIlluminanceLux);
                else if (key == "exposureMetering")
                {
                    int center = 0;
                    ok = static_cast<bool>(in >> center >> env.exposureCenterSigma >> env.exposureLowPercent >> env.exposureHighPercent);
                    env.exposureCenterWeighted = center != 0;
                }
                else if (key == "gravityFrame") ok = ReadQuotedText(in, env.gravityFrame);
                else if (key == "encounter") ok = ReadQuotedText(in, env.encounter);
                else if (key == "debrisTemplate")
                {
                    std::string name;
                    ok = ReadQuotedText(in, name);
                    if (ok) env.debrisTemplates.push_back(std::move(name));
                }
                else if (key == "celestialFrame")
                {
                    env.celestialFrame = true;
                    ok = static_cast<bool>(in >> env.epochJd >> env.siteLatitudeDeg >> env.siteLongitudeDeg);
                    int body = 0, rotating = 1;
                    if (ok && in >> body >> rotating) { env.frameBody = body; env.frameRotating = rotating != 0; }
                }
                else if (key == "ephemeris") ok = ReadQuotedText(in, env.ephemeris);
                else if (key == "oblateness") ok = static_cast<bool>(in >> env.oblateness);
                else if (key == "gravityBackend")
                {
                    std::string b;
                    ok = static_cast<bool>(in >> b);
                    env.gravityBackend = b == "gpu" ? ComputeBackend::Gpu : ComputeBackend::Cpu;
                }
                else if (key == "orbitPlane") ok = static_cast<bool>(in >> env.orbitPlaneNormal[0] >> env.orbitPlaneNormal[1] >> env.orbitPlaneNormal[2]);
                else if (key == "gameSolver") ok = static_cast<bool>(in >> env.solverIterations >> env.baumgarte >> env.penetrationSlop >> env.restitutionThreshold);
            }
            else if (current) ok = ReadEntityLine(*current, key, in);
            if (!ok) return fail("'" + key + "' satırı okunamadı", lineNumber);
        }
        scene = std::move(loaded);
        return true;
    }

    bool SceneSerializer::Save(const Scene& scene, const std::string& path, std::string* error)
    {
        std::ofstream out(Core::Utf8Path(path), std::ios::binary);
        if (!out)
        {
            if (error) *error = "Dosya yazılamadı: " + path;
            return false;
        }
        out << ToText(scene);
        return static_cast<bool>(out);
    }

    bool SceneSerializer::Load(Scene& scene, const std::string& path, std::string* error)
    {
        std::ifstream in(Core::Utf8Path(path), std::ios::binary);
        if (!in)
        {
            if (error) *error = "Dosya açılamadı: " + path;
            return false;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        return FromText(scene, buffer.str(), error);
    }
}
