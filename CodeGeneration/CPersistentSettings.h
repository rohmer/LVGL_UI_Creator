#pragma once
namespace CGeneration {
// Included only by exports with persistent-setting variables. The generated
// binding table owns no value copies: ui_variables remains the sole model.
inline constexpr const char* PersistentSettingsRuntime = R"UISET(
static const lvgl_settings_provider_t *ui_settings_provider;
static void *ui_settings_context;
static lv_timer_t *ui_settings_timer;
static bool ui_settings_busy;
static bool ui_settings_applying;
static char ui_settings_last_error[192];

static void ui_settings_fail(const char *operation, const ui_setting_binding_t *binding)
{
    if (!ui_settings_last_error[0])
        snprintf(ui_settings_last_error, sizeof ui_settings_last_error, "%s: %s/%s", operation, binding->store, binding->key);
}
static bool ui_settings_digits(const char *text, size_t first, size_t count)
{
    size_t i;
    for (i=first; i<first+count; ++i) if (text[i]<'0' || text[i]>'9') return false;
    return true;
}
static bool ui_settings_valid(const lvgl_settings_value_t *value, lvgl_settings_type_t type)
{
    const char *s; unsigned month, day, year; static const unsigned days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if (value->type!=type) return false;
    if (type==LVGL_SETTINGS_DOUBLE) return isfinite(value->real_value);
    if (type==LVGL_SETTINGS_UINT64) return value->unsigned_value<=(uint64_t)INT64_MAX;
    if (type!=LVGL_SETTINGS_STRING && type!=LVGL_SETTINGS_DATE && type!=LVGL_SETTINGS_TIME) return true;
    s=value->string_value; if (!s) return false;
    if (type==LVGL_SETTINGS_STRING) return true;
    if (type==LVGL_SETTINGS_TIME) {
        if (strlen(s)!=8 || s[2]!=':' || s[5]!=':' || !ui_settings_digits(s,0,2) || !ui_settings_digits(s,3,2) || !ui_settings_digits(s,6,2)) return false;
        return (s[0]-'0')*10+s[1]-'0'<24 && (s[3]-'0')*10+s[4]-'0'<60 && (s[6]-'0')*10+s[7]-'0'<60;
    }
    if (strlen(s)!=10 || s[4]!='-' || s[7]!='-' || !ui_settings_digits(s,0,4) || !ui_settings_digits(s,5,2) || !ui_settings_digits(s,8,2)) return false;
    year=(unsigned)(s[0]-'0')*1000u+(unsigned)(s[1]-'0')*100u+(unsigned)(s[2]-'0')*10u+(unsigned)(s[3]-'0');
    month=(unsigned)(s[5]-'0')*10u+(unsigned)(s[6]-'0'); day=(unsigned)(s[8]-'0')*10u+(unsigned)(s[9]-'0');
    return year && month>=1 && month<=12 && day>=1 && day<=days[month-1]+(month==2 && (!(year%400) || (!(year%4) && year%100)));
}
size_t ui_settings_pending_count(void)
{
    size_t i, count=0;
    for (i=0; i<UI_SETTING_COUNT; ++i) if (ui_setting_bindings[i].dirty) ++count;
    return count;
}
const char *ui_settings_error(void) { return ui_settings_last_error; }

/* Stage every selected value before committing each store once. A failed write
 * or commit retains its dirty bit, so the exact latest value can be retried.
 * Providers must stage writes and make them durable in commit, never in read. */
static bool ui_settings_flush(size_t selected, bool due_only)
{
    size_t i,j; bool result=true; uint32_t now=lv_tick_get();
    if (!ui_ready || ui_settings_busy || ui_settings_loading) return false;
    ui_settings_last_error[0]=0;
    for (i=0; i<UI_SETTING_COUNT; ++i) ui_setting_bindings[i].staged=false;
    ui_settings_busy=true;
    for (i=0; i<UI_SETTING_COUNT; ++i) {
        ui_setting_binding_t *binding=&ui_setting_bindings[i]; lvgl_settings_value_t value;
        if (!binding->dirty || (selected!=SIZE_MAX && selected!=i)) continue;
        if (due_only && (binding->policy!=1 || (uint32_t)(now-binding->changed_at)<binding->debounce_ms)) continue;
        if (due_only) binding->changed_at=now; /* Bound retries to the configured interval. */
        if (binding->blocked) {ui_settings_fail("Refresh required before saving",binding);result=false;continue;}
        if (!ui_settings_provider || !ui_settings_provider->write || !ui_settings_provider->commit) {
            ui_settings_fail("Settings provider is not attached",binding);result=false;continue;
        }
        value=binding->get();
        if (!ui_settings_valid(&value,binding->type)) {ui_settings_fail("Invalid setting value",binding);result=false;continue;}
        if (ui_settings_provider->write(ui_settings_context,binding->store,binding->key,&value)!=LVGL_SETTINGS_OK) {
            ui_settings_fail("Cannot stage setting",binding);result=false;continue;
        }
        binding->staged=true;
    }
    for (i=0; i<UI_SETTING_COUNT; ++i) {
        ui_setting_binding_t *binding=&ui_setting_bindings[i]; bool committed;
        if (!binding->staged) continue;
        committed=ui_settings_provider->commit(ui_settings_context,binding->store)==LVGL_SETTINGS_OK;
        if (!committed) {ui_settings_fail("Cannot commit settings",binding);result=false;}
        for (j=i; j<UI_SETTING_COUNT; ++j) if (ui_setting_bindings[j].staged && strcmp(ui_setting_bindings[j].store,binding->store)==0) {
            ui_setting_bindings[j].staged=false;
            if (committed) ui_setting_bindings[j].dirty=false;
        }
    }
    ui_settings_busy=false;
    return result;
}
bool ui_commit_settings(void) { return ui_settings_flush(SIZE_MAX,false); }
static void ui_settings_tick(lv_timer_t *timer)
{
    size_t i; bool pending=false;
    (void)ui_settings_flush(SIZE_MAX,true);
    for (i=0; i<UI_SETTING_COUNT; ++i) if (ui_setting_bindings[i].dirty && ui_setting_bindings[i].policy==1) pending=true;
    if (!pending) {ui_settings_timer=NULL;lv_timer_delete(timer);}
}
static void ui_settings_changed(size_t index)
{
    ui_setting_binding_t *binding=&ui_setting_bindings[index];
    if (ui_settings_loading || !binding->writable) return;
    binding->dirty=true; binding->changed_at=lv_tick_get();
    if (binding->policy==1 && !ui_settings_timer) {
        ui_settings_timer=lv_timer_create(ui_settings_tick,50,NULL);
        if (!ui_settings_timer) ui_settings_fail("Cannot start settings save timer",binding);
    }
}
static void ui_settings_finished(size_t index)
{
    if (!ui_settings_loading && !ui_settings_busy && ui_setting_bindings[index].policy==0)
        (void)ui_settings_flush(index,false);
}
bool ui_refresh_settings(void)
{
    size_t i; bool result=true;
    if (!ui_ready || ui_settings_busy || ui_settings_loading) return false;
    ui_settings_last_error[0]=0;
    ui_settings_busy=true; ui_settings_loading=true;
    for (i=0; i<UI_SETTING_COUNT; ++i) {
        ui_setting_binding_t *binding=&ui_setting_bindings[i]; lvgl_settings_value_t value={0}; lvgl_settings_result_t read;
        if (!binding->loadable) {binding->blocked=false;continue;}
        if (binding->dirty && !binding->blocked) continue;
        binding->blocked=true;
        if (!ui_settings_provider || !ui_settings_provider->read) {ui_settings_fail("Settings provider is not attached",binding);result=false;continue;}
        value.type=binding->type;
        read=ui_settings_provider->read(ui_settings_context,binding->store,binding->key,binding->type,&value);
        if (read==LVGL_SETTINGS_MISSING) {
            if (!binding->dirty) {
                bool applied; ui_settings_applying=true;applied=binding->reset();ui_settings_applying=false;
                if (!applied) {ui_settings_fail("Cannot restore setting default",binding);result=false;continue;}
            }
        } else if (read!=LVGL_SETTINGS_OK || !ui_settings_valid(&value,binding->type)) {
            ui_settings_fail("Cannot read setting",binding);result=false;continue;
        } else if (!binding->dirty) {
            bool applied; ui_settings_applying=true;applied=binding->set(&value);ui_settings_applying=false;
            if (!applied) {ui_settings_fail("Cannot apply setting",binding);result=false;continue;}
        }
        binding->blocked=false;
    }
    ui_settings_loading=false;ui_settings_busy=false;
    return result;
}
bool ui_set_settings_provider(const lvgl_settings_provider_t *provider, void *context)
{
    size_t i;
    if (!ui_ready || ui_settings_busy || ui_settings_loading) return false;
    if (ui_settings_provider && ui_settings_pending_count()) {
        snprintf(ui_settings_last_error,sizeof ui_settings_last_error,"Commit pending settings before replacing the provider");return false;
    }
    if (provider && !provider->read) for (i=0; i<UI_SETTING_COUNT; ++i) if (ui_setting_bindings[i].loadable) {
        snprintf(ui_settings_last_error,sizeof ui_settings_last_error,"Settings provider needs a read callback");return false;
    }
    ui_settings_provider=provider;ui_settings_context=context;
    for (i=0; i<UI_SETTING_COUNT; ++i) ui_setting_bindings[i].blocked=true;
    if (!provider) {ui_settings_last_error[0]=0;return true;}
    return ui_refresh_settings();
}
static void ui_settings_free(void)
{
    size_t i;
    if (ui_settings_timer) {lv_timer_delete(ui_settings_timer);ui_settings_timer=NULL;}
    for (i=0; i<UI_SETTING_COUNT; ++i) {ui_setting_bindings[i].dirty=false;ui_setting_bindings[i].blocked=true;ui_setting_bindings[i].staged=false;}
    ui_settings_provider=NULL;ui_settings_context=NULL;ui_settings_loading=false;ui_settings_busy=false;ui_settings_applying=false;ui_settings_last_error[0]=0;
}
)UISET";
}
