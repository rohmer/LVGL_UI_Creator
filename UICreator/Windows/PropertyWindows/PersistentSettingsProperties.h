#pragma once
#include <memory>
#include <lvgl/lvgl.h>
class PropertyWindow;
class CollapsableWindow;

class PersistentSettingsProperties {
public:
    explicit PersistentSettingsProperties(PropertyWindow* window);
    ~PersistentSettingsProperties();
    void Update();
    CollapsableWindow* Panel() const;
private:
    struct State;
    std::shared_ptr<State> state;
};
