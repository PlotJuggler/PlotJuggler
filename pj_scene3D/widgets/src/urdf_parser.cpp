// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#include "urdf_parser.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDomDocument>
#include <QDomElement>
#include <QString>
#include <QStringList>
#include <array>
#include <unordered_map>
using namespace Qt::StringLiterals;

namespace pj::scene3d {

namespace {

// Bound on the synchronous GUI-thread DOM parse: real URDFs are well under 10 MB of text and 32 MB leaves a margin.
// QDomDocument::setContent blocks the UI for the whole parse, so anything above is rejected before it reaches Qt
// (entity expansion and external entities are already mitigated by Qt 6's QXmlStreamReader layer: the residual risk is
// UI freeze).
constexpr std::size_t kMaxUrdfBytes = 32u * 1024u * 1024u;

template <std::size_t N>
bool parseDoubles(const QString& text, std::array<double, N>& out) {
  const QStringList toks = text.simplified().split(' ', Qt::SkipEmptyParts);
  if (static_cast<std::size_t>(toks.size()) < N) {
    return false;
  }
  for (std::size_t i = 0; i < N; ++i) {
    bool ok = false;
    out[i] = toks[static_cast<int>(i)].toDouble(&ok);
    if (!ok) {
      return false;
    }
  }
  return true;
}

double attrDouble(const QDomElement& el, const QString& name, double fallback) {
  if (!el.hasAttribute(name)) {
    return fallback;
  }
  bool ok = false;
  const double v = el.attribute(name).toDouble(&ok);
  return ok ? v : fallback;
}

// Reads <origin xyz rpy> into any target with origin_xyz/origin_rpy (LinkGeom or RobotJoint); missing attributes leave
// the target's defaults.
template <typename T>
void parseOriginInto(const QDomElement& parent, T& out) {
  const QDomElement origin = parent.firstChildElement(u"origin"_s);
  if (origin.isNull()) {
    return;
  }
  std::array<double, 3> xyz{0, 0, 0};
  std::array<double, 3> rpy{0, 0, 0};
  if (parseDoubles(origin.attribute(u"xyz"_s), xyz)) {
    out.origin_xyz = {xyz[0], xyz[1], xyz[2]};
  }
  if (parseDoubles(origin.attribute(u"rpy"_s), rpy)) {
    out.origin_rpy = {rpy[0], rpy[1], rpy[2]};
  }
}

bool parseGeometry(
    const QDomElement& parent, UrdfPackageResolver* resolver, const std::string& urdf_dir, bool source_is_url,
    const QMap<QString, QUrl>& package_url_roots, bool remote_only, const UrdfParseLimits* limits, GeomShape& out,
    std::string& error) {
  const QDomElement geo = parent.firstChildElement(u"geometry"_s);
  if (geo.isNull()) {
    return false;
  }

  if (const QDomElement box = geo.firstChildElement(u"box"_s); !box.isNull()) {
    GeomBox b;
    std::array<double, 3> s{1, 1, 1};
    if (parseDoubles(box.attribute(u"size"_s), s)) {
      b.size = {s[0], s[1], s[2]};
    }
    out = b;
    return true;
  }
  if (const QDomElement cyl = geo.firstChildElement(u"cylinder"_s); !cyl.isNull()) {
    GeomCylinder c;
    c.radius = attrDouble(cyl, u"radius"_s, 1.0);
    c.length = attrDouble(cyl, u"length"_s, 1.0);
    out = c;
    return true;
  }
  if (const QDomElement sph = geo.firstChildElement(u"sphere"_s); !sph.isNull()) {
    GeomSphere s;
    s.radius = attrDouble(sph, u"radius"_s, 1.0);
    out = s;
    return true;
  }
  if (const QDomElement mesh = geo.firstChildElement(u"mesh"_s); !mesh.isNull()) {
    GeomMesh m;
    const QByteArray filename = mesh.attribute(u"filename"_s).toUtf8();
    if (limits != nullptr && limits->max_string_bytes != 0U &&
        static_cast<std::size_t>(filename.size()) > limits->max_string_bytes) {
      error =
          QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF mesh reference exceeds the browser string limit")
              .toStdString();
      return false;
    }
    m.filename = filename.toStdString();
    std::array<double, 3> sc{1, 1, 1};
    if (parseDoubles(mesh.attribute(u"scale"_s), sc)) {
      m.scale = {sc[0], sc[1], sc[2]};
    }
    if (resolver != nullptr && !m.filename.empty()) {
      const ResolvedMesh r = resolver->resolveUri(m.filename, urdf_dir, source_is_url, package_url_roots, remote_only);
      m.resolved = r.resolved;
      m.resolved_path = r.path;
      m.issue = r.issue;
      m.unresolved_package = r.package;
    }
    out = m;
    return true;
  }
  return false;
}

// Reads a <color rgba> element; nullopt when the element is null or "rgba" fails to parse. The default
// {0.7,0.7,0.7,1.0} lives here so all callers share the same fallback.
std::optional<glm::vec4> readColorRgba(const QDomElement& color_el) {
  if (color_el.isNull()) {
    return std::nullopt;
  }
  std::array<double, 4> rgba{0.7, 0.7, 0.7, 1.0};
  if (!parseDoubles(color_el.attribute(u"rgba"_s), rgba)) {
    return std::nullopt;
  }
  return glm::vec4{
      static_cast<float>(rgba[0]), static_cast<float>(rgba[1]), static_cast<float>(rgba[2]),
      static_cast<float>(rgba[3])};
}

void parseMaterial(
    const QDomElement& parent, const UrdfParseLimits* limits,
    const std::unordered_map<std::string, glm::vec4>& materials, LinkGeom& geom, std::string& error) {
  const QDomElement mat = parent.firstChildElement(u"material"_s);
  if (mat.isNull()) {
    return;
  }
  if (auto rgba = readColorRgba(mat.firstChildElement(u"color"_s))) {
    geom.color = *rgba;
    geom.has_color = true;
    return;
  }
  const QByteArray name_bytes = mat.attribute(u"name"_s).toUtf8();
  if (limits != nullptr && limits->max_string_bytes != 0U &&
      static_cast<std::size_t>(name_bytes.size()) > limits->max_string_bytes) {
    error = QCoreApplication::translate(
                "pj::scene3d::UrdfParser", "URDF material reference exceeds the browser string limit")
                .toStdString();
    return;
  }
  const std::string name = name_bytes.toStdString();
  if (!name.empty()) {
    auto it = materials.find(name);
    if (it != materials.end()) {
      geom.color = it->second;
      geom.has_color = true;
    }
  }
}

bool parseGeomElement(
    const QDomElement& el, UrdfPackageResolver* resolver, const std::string& urdf_dir, bool source_is_url,
    const QMap<QString, QUrl>& package_url_roots, bool remote_only, const UrdfParseLimits* limits,
    const std::unordered_map<std::string, glm::vec4>& materials, LinkGeom& out, std::string& error) {
  if (!parseGeometry(el, resolver, urdf_dir, source_is_url, package_url_roots, remote_only, limits, out.shape, error)) {
    return false;
  }
  parseOriginInto(el, out);
  parseMaterial(el, limits, materials, out, error);
  return error.empty();
}

// Adds the named color a <visual> gives inline to `materials`, for the elements read after it to reference by name; a
// name already there keeps its color. Returns the error when a limit is exceeded. Not for a <collision>: urdfdom reads
// no material there.
[[nodiscard]] std::optional<std::string> defineVisualMaterial(
    const QDomElement& visual, const UrdfParseLimits* limits, std::unordered_map<std::string, glm::vec4>& materials) {
  const QDomElement mat = visual.firstChildElement(u"material"_s);
  const QByteArray name_bytes = mat.attribute(u"name"_s).toUtf8();
  const auto rgba = readColorRgba(mat.firstChildElement(u"color"_s));
  if (name_bytes.isEmpty() || !rgba) {
    return std::nullopt;
  }
  if (limits != nullptr && limits->max_string_bytes != 0U &&
      static_cast<std::size_t>(name_bytes.size()) > limits->max_string_bytes) {
    return QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF material name exceeds the browser string limit")
        .toStdString();
  }
  materials.try_emplace(name_bytes.toStdString(), *rgba);
  if (limits != nullptr && limits->max_materials != 0U && materials.size() > limits->max_materials) {
    return QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF exceeds the browser material limit")
        .toStdString();
  }
  return std::nullopt;
}

JointType jointTypeFromString(const QString& type) {
  if (type == "fixed"_L1) {
    return JointType::kFixed;
  }
  if (type == "revolute"_L1) {
    return JointType::kRevolute;
  }
  if (type == "continuous"_L1) {
    return JointType::kContinuous;
  }
  if (type == "prismatic"_L1) {
    return JointType::kPrismatic;
  }
  if (type == "floating"_L1) {
    return JointType::kFloating;
  }
  if (type == "planar"_L1) {
    return JointType::kPlanar;
  }
  return JointType::kOther;
}

// Tag name of the first xacro element in document order, empty when there is none. Only elements count: a generated
// URDF keeps its source's comments, a commented-out <xacro:include> among them. The document is parsed without
// namespace processing, so the tag name carries the prefix and the prefix needs no xmlns declaration.
QString firstXacroTag(const QDomElement& root) {
  for (QDomElement el = root; !el.isNull();) {
    if (el.tagName().startsWith("xacro:"_L1)) {
      return el.tagName();
    }
    QDomElement next = el.firstChildElement();
    while (next.isNull() && !el.isNull()) {  // no child: the next sibling of the nearest ancestor that has one
      next = el.nextSiblingElement();
      if (next.isNull()) {
        el = el.parentNode().toElement();
      }
    }
    el = next;
  }
  return {};
}

std::string xacroError(const QString& evidence) {
  return QCoreApplication::translate(
             "pj::scene3d::UrdfParser",
             "Unsupported format: xacro (%1). Only a fully expanded URDF can be loaded: run `xacro "
             "robot.urdf.xacro name:=value > robot.urdf` with the arguments your launch file passes. A recorded "
             "/robot_description normally holds the expanded robot.")
      .arg(evidence)
      .toStdString();
}

}  // namespace

std::pair<std::optional<RobotModel>, std::string> parseUrdf(
    const std::string& xml, UrdfPackageResolver* resolver, const std::string& urdf_dir, bool source_is_url,
    const std::string& filename, const UrdfParseLimits* limits, const QMap<QString, QUrl>& package_url_roots,
    bool remote_only) {
  if (QString::fromStdString(filename).endsWith(".xacro"_L1, Qt::CaseInsensitive)) {
    return {
        std::nullopt,
        xacroError(QCoreApplication::translate("pj::scene3d::UrdfParser", "the file name ends in .xacro"))};
  }
  if (xml.size() > kMaxUrdfBytes) {
    const double size_mib = static_cast<double>(xml.size()) / (1024.0 * 1024.0);
    return {
        std::nullopt,
        QCoreApplication::translate("pj::scene3d::UrdfParser", "robot_description too large (%1 MiB, limit 32 MiB)")
            .arg(static_cast<int>(size_mib + 0.5))
            .toStdString()};
  }

  QDomDocument doc;
  const QByteArray bytes = QByteArray::fromStdString(xml);
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
  const auto result = doc.setContent(bytes);
  if (!result) {
    return {
        std::nullopt, QCoreApplication::translate("pj::scene3d::UrdfParser", "Parse error: %1")
                          .arg(result.errorMessage)
                          .toStdString()};
  }
#else
  QString error_msg;
  int error_line = 0;
  int error_col = 0;
  if (!doc.setContent(bytes, &error_msg, &error_line, &error_col)) {
    return {
        std::nullopt,
        QCoreApplication::translate("pj::scene3d::UrdfParser", "Parse error: %1").arg(error_msg).toStdString()};
  }
#endif

  const QDomElement root = doc.documentElement();
  if (root.isNull()) {
    return {
        std::nullopt,
        QCoreApplication::translate("pj::scene3d::UrdfParser", "Parse error: empty document").toStdString()};
  }
  // A xacro element is never skipped: the robot would be drawn without the part it stands for.
  if (const QString xacro_tag = firstXacroTag(root); !xacro_tag.isEmpty()) {
    return {
        std::nullopt, xacroError(QCoreApplication::translate("pj::scene3d::UrdfParser", "found <%1>").arg(xacro_tag))};
  }
  const QString root_tag = root.tagName();
  if (root_tag != "robot"_L1) {
    return {
        std::nullopt, QCoreApplication::translate("pj::scene3d::UrdfParser", "Format '%1' is not supported — only URDF")
                          .arg(root_tag)
                          .toStdString()};
  }

  RobotModel model;

  std::unordered_map<std::string, glm::vec4> materials;
  std::size_t material_count = 0;
  for (QDomElement mat = root.firstChildElement(u"material"_s); !mat.isNull();
       mat = mat.nextSiblingElement(u"material"_s)) {
    if (limits != nullptr && limits->max_materials != 0U && ++material_count > limits->max_materials) {
      return {
          std::nullopt,
          QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF exceeds the browser material limit")
              .toStdString()};
    }
    const QByteArray name_bytes = mat.attribute(u"name"_s).toUtf8();
    if (limits != nullptr && limits->max_string_bytes != 0U &&
        static_cast<std::size_t>(name_bytes.size()) > limits->max_string_bytes) {
      return {
          std::nullopt,
          QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF material name exceeds the browser string limit")
              .toStdString()};
    }
    const std::string name = name_bytes.toStdString();
    if (name.empty()) {
      continue;
    }
    if (auto rgba = readColorRgba(mat.firstChildElement(u"color"_s))) {
      materials[name] = *rgba;
    }
  }

  // Links; <joint> is intentionally skipped here.
  std::size_t geometry_count = 0;
  for (QDomElement link_el = root.firstChildElement(u"link"_s); !link_el.isNull();
       link_el = link_el.nextSiblingElement(u"link"_s)) {
    if (limits != nullptr && limits->max_links != 0U && model.links.size() >= limits->max_links) {
      return {
          std::nullopt,
          QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF exceeds the browser link limit").toStdString()};
    }
    RobotLink link;
    const QByteArray link_name = link_el.attribute(u"name"_s).toUtf8();
    if (limits != nullptr && limits->max_string_bytes != 0U &&
        static_cast<std::size_t>(link_name.size()) > limits->max_string_bytes) {
      return {
          std::nullopt,
          QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF link name exceeds the browser string limit")
              .toStdString()};
    }
    link.name = link_name.toStdString();

    for (QDomElement v = link_el.firstChildElement(u"visual"_s); !v.isNull(); v = v.nextSiblingElement(u"visual"_s)) {
      LinkGeom g;
      std::string error;
      if (parseGeomElement(
              v, resolver, urdf_dir, source_is_url, package_url_roots, remote_only, limits, materials, g, error)) {
        if (limits != nullptr && limits->max_geometries != 0U && geometry_count >= limits->max_geometries) {
          return {
              std::nullopt,
              QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF exceeds the browser geometry limit")
                  .toStdString()};
        }
        ++geometry_count;
        link.visuals.push_back(std::move(g));
        if (auto material_error = defineVisualMaterial(v, limits, materials)) {
          return {std::nullopt, std::move(*material_error)};
        }
      } else if (!error.empty()) {
        return {std::nullopt, std::move(error)};
      }
    }
    for (QDomElement c = link_el.firstChildElement(u"collision"_s); !c.isNull();
         c = c.nextSiblingElement(u"collision"_s)) {
      LinkGeom g;
      std::string error;
      if (parseGeomElement(
              c, resolver, urdf_dir, source_is_url, package_url_roots, remote_only, limits, materials, g, error)) {
        if (limits != nullptr && limits->max_geometries != 0U && geometry_count >= limits->max_geometries) {
          return {
              std::nullopt,
              QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF exceeds the browser geometry limit")
                  .toStdString()};
        }
        ++geometry_count;
        link.collisions.push_back(std::move(g));
      } else if (!error.empty()) {
        return {std::nullopt, std::move(error)};
      }
    }

    if (model.root_link.empty()) {
      model.root_link = link.name;  // first declared link
    }
    model.links.push_back(std::move(link));
  }

  // Pass 3 — joints. We keep the kinematic edge (parent/child/type/origin) so a
  // FIXED joint can later be injected as a static TF bridge for a frame the data
  // never publishes; link poses still come from the live TF tree. A joint missing
  // its parent or child link is skipped (it cannot define an edge).
  std::size_t joint_count = 0;
  for (QDomElement joint_el = root.firstChildElement(u"joint"_s); !joint_el.isNull();
       joint_el = joint_el.nextSiblingElement(u"joint"_s)) {
    ++joint_count;
    if (limits != nullptr && limits->max_joints != 0U && joint_count > limits->max_joints) {
      return {
          std::nullopt,
          QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF exceeds the browser joint limit").toStdString()};
    }
    RobotJoint joint;
    const QByteArray joint_name = joint_el.attribute(u"name"_s).toUtf8();
    const QByteArray parent_name = joint_el.firstChildElement(u"parent"_s).attribute(u"link"_s).toUtf8();
    const QByteArray child_name = joint_el.firstChildElement(u"child"_s).attribute(u"link"_s).toUtf8();
    if (limits != nullptr && limits->max_string_bytes != 0U &&
        (static_cast<std::size_t>(joint_name.size()) > limits->max_string_bytes ||
         static_cast<std::size_t>(parent_name.size()) > limits->max_string_bytes ||
         static_cast<std::size_t>(child_name.size()) > limits->max_string_bytes)) {
      return {
          std::nullopt,
          QCoreApplication::translate("pj::scene3d::UrdfParser", "URDF joint field exceeds the browser string limit")
              .toStdString()};
    }
    joint.name = joint_name.toStdString();
    joint.type = jointTypeFromString(joint_el.attribute(u"type"_s));
    joint.parent = parent_name.toStdString();
    joint.child = child_name.toStdString();
    if (joint.parent.empty() || joint.child.empty()) {
      continue;
    }
    parseOriginInto(joint_el, joint);
    model.joints.push_back(std::move(joint));
  }

  if (model.links.empty()) {
    return {
        std::nullopt,
        QCoreApplication::translate("pj::scene3d::UrdfParser", "Parse error: <robot> has no <link> elements")
            .toStdString()};
  }
  return {std::move(model), std::string{}};
}

}  // namespace pj::scene3d
