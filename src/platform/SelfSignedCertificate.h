#pragma once

#include "core/Id.h"

#include <QByteArray>
#include <QString>
#include <optional>

namespace ThatDoIt {

struct GeneratedCertificate
{
    QByteArray certificateDer;
    QByteArray privateKeyDer;
};

class SelfSignedCertificate
{
public:
    [[nodiscard]] static std::optional<GeneratedCertificate> generate(
        const Id &deviceId, QString *errorMessage = nullptr);
};

} // namespace ThatDoIt
