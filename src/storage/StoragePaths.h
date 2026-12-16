#pragma once

#include <QString>

namespace ThatDoIt {

// Database location is injected so production uses the platform application-data
// directory while tests can provide isolated temporary directories.
class IStoragePaths
{
public:
    virtual ~IStoragePaths();

    [[nodiscard]] virtual QString dataDirectory() const = 0;
};

class StandardStoragePaths final : public IStoragePaths
{
public:
    [[nodiscard]] QString dataDirectory() const override;
};

} // namespace ThatDoIt
