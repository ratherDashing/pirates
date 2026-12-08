#include "ui/FxWidgets.h"

#include <math.h>

#include <NiPick.h>
#include <NiStream.h>

#include "core/Profiler.h"
#include "game/GameGlobals.h"
#include "render/FEntity.h"
#include "render/GameCamera.h"
#include "render/Renderer.h"
#include "render/Widescreen.h"
#include "ui/FxInputWidgets.h"
#include "ui/FxPane.h"
#include "ui/FxText.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif

NiImplementRTTI(FxButton, FxWidget);
NiImplementRTTI(FxScrollbar, FxWidget);
NiImplementRTTI(FxText, FxWidget);

FInterface::FInterface() {
    m_widgets = NULL;
    NiRegisterStream(FxText);
    NiRegisterStream(FxWidget);
    NiRegisterStream(FxDragWidget);
    NiRegisterStream(FxButton);
    NiRegisterStream(FxCheckBox);
    NiRegisterStream(FxRadioButton);
    NiRegisterStream(FxEditBox);
    NiRegisterStream(FxListBox);
    NiRegisterStream(FxScrollbar);
    NiRegisterStream(FxDropDownBox);
}

void FInterface::Render(unsigned int clearMode) {
    static ProfileRecord s_record("FInterface::Render");
    Profiler::Get()->Begin(&s_record);
    if (m_widgets != NULL) {
        m_widgets->Render(clearMode);
    }
    Profiler::Get()->End(&s_record);
}

bool FInterface::OnMouse(UINT msg, WPARAM wParam, LPARAM lParam) {
    unsigned int flags = (FXM_Move << (msg - WM_MOUSEFIRST)) | (wParam & FXM_KeyStateMask);
    unsigned int x = LOWORD(lParam);
    unsigned int y = HIWORD(lParam);
    if (flags & (FXM_Wheel | FXM_XDown)) {
        POINT point;
        point.x = x;
        point.y = y;
#ifdef PIRATES_LINUX
        SdlScreenToClient(&point);
#else
        ScreenToClient(g_hRenderWindow, &point);
#endif
#ifdef PIRATES_MODERN
        // Widescreen: the client point moved onto the centred 4:3 interface, as FilterInputMessage does for the other
        // mouse messages; vanilla stretches the interface over the window.
        LPARAM mapped = MapMouseLParam(MAKELPARAM(point.x, point.y));
        x = LOWORD(mapped);
        y = HIWORD(mapped);
#else
        x = point.x;
        y = point.y;
#endif
    }
    // The backbuffer's size is asked for and not used: the widgets get window pixels (the hit test scales them).
    g_spRenderer->GetBackbufferWidth();
    g_spRenderer->GetBackbufferHeight();
    bool overWidget = false;
    if (m_widgets != NULL) {
        overWidget = m_widgets->OnMouse(x, y, flags);
    }
    return overWidget;
}

void FInterface::Update(float deltaTime) {
    static ProfileRecord s_record("FInterface::Update");
    Profiler::Get()->Begin(&s_record);
    if (m_widgets != NULL) {
        m_widgets->Update(deltaTime);
    }
    Profiler::Get()->End(&s_record);
}

NiObject* FxDropDownBox::CreateObject() {
    return new FxDropDownBox;
}

NiObject* FxScrollbar::CreateObject() {
    return new FxScrollbar;
}

NiObject* FxListBox::CreateObject() {
    return new FxListBox;
}

NiObject* FxEditBox::CreateObject() {
    return new FxEditBox;
}

NiObject* FxRadioButton::CreateObject() {
    return new FxRadioButton;
}

NiObject* FxCheckBox::CreateObject() {
    return new FxCheckBox;
}

NiObject* FxButton::CreateObject() {
    return new FxButton;
}

NiObject* FxDragWidget::CreateObject() {
    return new FxDragWidget;
}

NiObject* FxWidget::CreateObject() {
    return new FxWidget((const char*)-1, NULL, 0.0f, 0.0f, 0.0f, 1.0f, NULL);
}

NiObject* FxText::CreateObject() {
    return new FxText;
}

FxScrollbar::FxScrollbar(const char* name, const char* trackTexture, const char* thumbModel, const char* upModel,
                         const char* downModel, float x, float y, float z, float height, float width,
                         float tileLength, FxWidget* parent, bool vertical)
    : FxWidget(name, NULL, x, y, z, 1.0f, parent) {
    m_vertical = vertical;
    NiRect<float> range(width * -0.5f, width * 0.5f, height * -0.5f, height * 0.5f);
    AddTrack(trackTexture, range, tileLength);
    m_thumb = new FxDragWidget(NULL, thumbModel, 0.0f, 0.0f, 0.0f, 1.0f, this);
    m_upButton = new FxButton(NULL, upModel, 0.0f, 0.0f, 0.0f, this);
    m_downButton = new FxButton(NULL, downModel, 0.0f, 0.0f, 0.0f, this);
    // The thumb moves between the buttons.
    if (m_vertical) {
        range.m_left = 0.0f;
        range.m_right = 0.0f;
        m_upButton->Move(NiPoint3(0.0f, height * -0.5f, 0.0f));
        m_downButton->Move(NiPoint3(0.0f, height * 0.5f, 0.0f));
        range.m_top += NiAbs(GetBounds(m_upButton).m_max.y - GetBounds(m_upButton).m_min.y) * 0.5f;
        range.m_bottom -= NiAbs(GetBounds(m_upButton).m_max.y - GetBounds(m_upButton).m_min.y) * 0.5f;
    } else {
        range.m_top = 0.1f;
        range.m_bottom = 0.1f;
        m_upButton->PlaceAt(NiPoint3(width * -0.5f, 0.0f, 0.0f), this);
        m_downButton->PlaceAt(NiPoint3(width * 0.5f, 0.0f, 0.0f), this);
        range.m_left -= NiAbs(GetBounds(m_upButton).m_max.x - GetBounds(m_upButton).m_min.x) * 0.5f;
        range.m_right += NiAbs(GetBounds(m_downButton).m_max.x - GetBounds(m_downButton).m_min.x) * 0.5f;
    }
    m_thumb->SetDragRange(range);
}

bool FxScrollbar::OnEvent(FxWidget* widget, int event, int arg1, int arg2) {
    bool forward = true;
    if (m_pListener != NULL) {
        forward = m_pListener->OnEvent(widget, event, arg1, arg2);
        if (!forward) {
            return forward;
        }
    }
    if (GetParent() == NULL) {
        return forward;
    }
    if (widget == m_upButton) {
        if (event == FXE_Click || event == FXE_DoubleClick) {
            StepBack();
            FxWidget::OnEvent(this, FXE_WheelUp, arg1, arg2);
            forward = false;
        }
        m_manager->SetFocus(this);
    } else if (widget == m_downButton) {
        if (event == FXE_Click || event == FXE_DoubleClick) {
            StepForward();
            FxWidget::OnEvent(this, FXE_WheelDown, arg1, arg2);
            forward = false;
        }
        m_manager->SetFocus(this);
    } else if (widget == m_thumb) {
        // arg1 is the number of steps the thumb was dragged; each is reported as one.
        if (event == FXE_StepY || event == FXE_StepX) {
            if (arg1 < 0) {
                for (int i = abs(arg1); i > 0; i--) {
                    FxWidget::OnEvent(this, FXE_WheelUp, arg1, arg2);
                }
            } else {
                for (int i = arg1; i > 0; i--) {
                    FxWidget::OnEvent(this, FXE_WheelDown, arg1, arg2);
                }
            }
            forward = false;
        }
        m_manager->SetFocus(this);
    } else if (NiIsKindOf(FxPane, widget) && event == FXE_Click) {
        OnTrackClick(LOWORD(arg1), HIWORD(arg1));
    }
    if (forward) {
        return FxWidget::OnEvent(widget, event, arg1, arg2);
    }
    return forward;
}

bool FxScrollbar::OnKey(int key, bool shift) {
    if (GetParent() != NULL) {
        if (key == VK_UP || key == VK_PRIOR || key == VK_HOME) {
            FxWidget::OnEvent(this, FXE_WheelUp, key, 0);
        } else if (key == VK_DOWN || key == VK_NEXT || key == VK_END) {
            FxWidget::OnEvent(this, FXE_WheelDown, key, 0);
        }
    }
    return false;
}

void FxScrollbar::SetStepCount(int count) {
    FxDragWidget* thumb = m_thumb;
    if (m_vertical) {
        thumb->m_stepCountY = count;
        thumb->m_stepCountX = 1;
        if (count == 0) {
            thumb->m_stepCountY = 1;
        }
    } else {
        thumb->m_stepCountX = count;
        thumb->m_stepCountY = 0;
        if (count == 0) {
            thumb->m_stepCountX = 1;
        }
        thumb->m_stepCountY = 1;
    }
}

void FxScrollbar::StepForward() {
    if (m_vertical) {
        m_thumb->SetStepY(m_thumb->GetStepY() + 1);
    } else {
        m_thumb->SetStepX(m_thumb->GetStepX() + 1);
    }
}

void FxScrollbar::StepBack() {
    if (m_vertical) {
        m_thumb->SetStepY(m_thumb->GetStepY() - 1);
    } else {
        m_thumb->SetStepX(m_thumb->GetStepX() - 1);
    }
}

int FxScrollbar::GetStep() const {
    return m_vertical ? m_thumb->GetStepY() : m_thumb->GetStepX();
}

// The click is in window pixels, the thumb's range in interface units: the pixel is scaled to the 1024 x 768
// interface and taken from the bar's top (left) end, less half a button.
void FxScrollbar::OnTrackClick(int x, int y) {
    if (m_vertical) {
        FxBoundingBox bounds = GetBounds(this);
        float extent = bounds.m_max.y - bounds.m_min.y;
        float pixel = (float)y;
        float offset = pixel / (int)g_spRenderer->GetBackbufferHeight() * FX_INTERFACE_HEIGHT;
        m_thumb->MoveToY(offset - (GetPosition().y - NiAbs(extent) * 0.5f));
    } else {
        FxBoundingBox bounds = GetBounds(this);
        float extent = bounds.m_max.x - bounds.m_min.x;
        float pixel = (float)x;
        float offset = pixel / (int)g_spRenderer->GetBackbufferWidth() * FX_INTERFACE_WIDTH;
        m_thumb->MoveToX(offset - (GetPosition().x - NiAbs(extent) * 0.5f));
    }
}

// Tiles the rectangle along the bar with panes of the texture, tileLength (or the texture's size) long; the last
// tile ends at the rectangle's far end and may overlap the one before.
void FxScrollbar::AddTrack(const char* texturePath, const NiRect<float>& rect, float tileLength) {
    float textureHeight;
    float textureWidth;
    if (tileLength < 0.0f) {
        NiTexture* texture = LoadTexture(texturePath, NULL);
        textureHeight = (float)texture->GetHeight();
        textureWidth = (float)texture->GetWidth();
    }
    NiRect<float> tile;
    if (m_vertical) {
        if (tileLength < 0.0f) {
            tileLength = textureHeight;
        }
        tile.m_left = rect.m_left;
        tile.m_right = rect.m_right;
        int count = (int)((rect.m_bottom - rect.m_top) / tileLength);
        for (int i = 0; i < count; i++) {
            tile.m_bottom = i * tileLength + rect.m_top;
            tile.m_top = tile.m_bottom + tileLength;
            new FxPane(NULL, texturePath, tile, NULL, this);
        }
        tile.m_bottom = rect.m_bottom;
        tile.m_top = rect.m_bottom - tileLength;
    } else {
        if (tileLength < 0.0f) {
            tileLength = textureWidth;
        }
        tile.m_bottom = rect.m_top;
        tile.m_top = rect.m_bottom;
        int count = (int)((rect.m_right - rect.m_left) / tileLength);
        for (int i = 0; i < count; i++) {
            tile.m_left = i * tileLength + rect.m_left;
            tile.m_right = tile.m_left + tileLength;
            new FxPane(NULL, texturePath, tile, NULL, this);
        }
        tile.m_right = rect.m_right;
        tile.m_left = rect.m_right - tileLength;
    }
    new FxPane(NULL, texturePath, tile, NULL, this);
}

void FxScrollbar::LoadBinary(NiStream& stream) {
    FxWidget::LoadBinary(stream);
    float version;
    stream.Istr().Read(&version, sizeof(version));
    stream.ReadLinkID();
    stream.ReadLinkID();
    stream.ReadLinkID();
}

void FxScrollbar::SaveBinary(NiStream& stream) {
    FxWidget::SaveBinary(stream);
    float version = 1.0f;
    stream.Ostr().Write(&version, sizeof(version));
    stream.SaveLinkID(m_thumb);
    stream.SaveLinkID(m_upButton);
    stream.SaveLinkID(m_downButton);
}

void FxScrollbar::LinkObject(NiStream& stream) {
    NiNode::LinkObject(stream);
    m_thumb = (FxDragWidget*)stream.GetObjectFromLinkID();
    m_upButton = (FxButton*)stream.GetObjectFromLinkID();
    m_downButton = (FxButton*)stream.GetObjectFromLinkID();
}

void FxButton::LoadBinary(NiStream& stream) {
    FxWidget::LoadBinary(stream);
    float version;
    stream.Istr().Read(&version, sizeof(version));
}

void FxButton::SaveBinary(NiStream& stream) {
    FxWidget::SaveBinary(stream);
    float version = 1.0f;
    stream.Ostr().Write(&version, sizeof(version));
}

FxWidgetManager::FxWidgetManager() {
    m_focus = NULL;
    m_hover = NULL;
    m_leftDown = NULL;
    m_middleDown = NULL;
    m_rightDown = NULL;
#ifdef PIRATES_MODERN
    // Widescreen: the 1024 x 768 interface fitted to the screen's height and centred (Render refits it after a
    // resolution change); vanilla's +-0.5 x +-0.375 stretches it over any window.
    float halfWidth;
    float halfHeight;
    GetInterfaceFrustum(&halfWidth, &halfHeight);
    NiFrustum frustum(-halfWidth, halfWidth, halfHeight, -halfHeight, 921.6f, 1536.0f, false);
#else
    NiFrustum frustum(-0.5f, 0.5f, 0.375f, -0.375f, 921.6f, 1536.0f, false);
#endif
    m_root = new FxWidget("FullScreen", NULL, 0.0f, 0.0f, 0.0f, 1.0f, NULL);
    m_root->SetPosition(-FX_INTERFACE_WIDTH / 2, -FX_INTERFACE_HEIGHT / 2, 0.0f);
    m_root->Update(0.0f, true);
    m_spCamera = new GameCamera(45.0f);
    m_spCamera->AttachScene(m_root);
    m_spCamera->SetViewFrustum(frustum);
    m_spCamera->SetTranslate(NiPoint3(0.0f, -FX_INTERFACE_WIDTH, 0.0f));
    m_spCamera->Animate(0.0f);
    m_widgetsByName = new NiTStringPointerMap<FxWidget*>;
    m_time = 0.0f;
#ifdef PIRATES_MODERN
    m_timeSum = 0.0;
#endif
    m_pBackdropEntity = NULL;
    m_pBackdropCamera = NULL;
    g_interfaceClipRect[0] = 0;
    g_interfaceClipRect[2] = 0;
    g_interfaceClipRect[1] = 0;
    g_interfaceClipRect[3] = 0;
    m_spAccumulator = new FInterfaceAccumulator;
}

FxWidgetManager::~FxWidgetManager() {
    if (m_widgetsByName != NULL) {
        delete m_widgetsByName;
        m_widgetsByName = NULL;
    }
    m_root = NULL;
    m_spCamera = NULL;
    if (m_pBackdropCamera != NULL) {
        m_pBackdropCamera->SetScene(NULL);
        if (m_pBackdropEntity != NULL) {
            delete m_pBackdropEntity;
            m_pBackdropEntity = NULL;
        }
        m_pBackdropCamera = NULL;
    }
}

void FxWidgetManager::AddWidget(FxWidget* widget) {
    for (unsigned int i = 0; i < widget->GetArrayCount(); i++) {
        NiAVObject* child = widget->GetAt(i);
        if (child != NULL && NiIsKindOf(FxWidget, child)) {
            AddWidget(static_cast<FxWidget*>(child));
        }
    }
    m_widgetsByName->SetAt(widget->GetName(), widget);
    widget->m_manager = this;
    if (widget->m_pListener != NULL) {
        m_listeners.AddTail(widget->m_pListener);
    }
    widget->OnAdded();
}

void FxWidgetManager::RemoveWidget(FxWidget* widget) {
    if (widget == m_hover) {
        m_hover = NULL;
    }
    if (widget == m_focus) {
        m_focus = NULL;
    }
    if (widget == m_leftDown) {
        m_leftDown = NULL;
    }
    if (widget == m_middleDown) {
        m_middleDown = NULL;
    }
    if (widget == m_rightDown) {
        m_rightDown = NULL;
    }
    for (unsigned int i = 0; i < widget->GetArrayCount(); i++) {
        NiAVObject* child = widget->GetAt(i);
        if (child != NULL && NiIsKindOf(FxWidget, child)) {
            RemoveWidget(static_cast<FxWidget*>(child));
        }
    }
    m_widgetsByName->RemoveAt(widget->GetName());
    widget->m_manager = NULL;
    if (widget->m_pListener != NULL) {
        NiTListIterator pos = m_listeners.FindPos(widget->m_pListener);
        if (pos != NULL) {
            m_listeners.RemovePos(pos);
        }
    }
    widget->OnRemoved();
}

void FxWidgetManager::DetachWidget(FxWidget* widget) {
    if (widget != NULL) {
        RemoveWidget(widget);
        widget->GetParent()->DetachChild(widget);
    }
}

void FxWidgetManager::Render(unsigned int clearMode) {
    if (this == NULL || m_spCamera == NULL || m_root == NULL) {
        return;
    }
#ifdef PIRATES_MODERN
    // Widescreen: the manager keeps the camera it was made with; its frustum follows the screen's shape, also after a
    // resolution change. Vanilla's frustum is fixed.
    {
        float halfWidth;
        float halfHeight;
        GetInterfaceFrustum(&halfWidth, &halfHeight);
        NiFrustum frustum = m_spCamera->GetViewFrustum();
        if (frustum.m_fRight != halfWidth || frustum.m_fTop != halfHeight) {
            frustum.m_fLeft = -halfWidth;
            frustum.m_fRight = halfWidth;
            frustum.m_fTop = halfHeight;
            frustum.m_fBottom = -halfHeight;
            m_spCamera->SetViewFrustum(frustum);
        }
    }
#endif
    if (clearMode != 0) {
        m_spCamera->Clear(clearMode);
    }
    if (m_pBackdropEntity != NULL && m_pBackdropCamera != NULL) {
        m_pBackdropCamera->Click();
    }
    NiCamera* camera = m_spCamera;
    NiRenderer* renderer = camera->GetRenderer();
    renderer->SetCameraData(camera->GetWorldLocation(), camera->GetWorldDirection(), camera->GetWorldUpVector(),
                            camera->GetWorldRightVector(), camera->GetViewFrustum(), camera->GetViewPort());
    NiAccumulatorPtr spSorter = renderer->GetSorter();
    renderer->SetSorter(m_spAccumulator);
    renderer->BeginPaint();
    m_spAccumulator->StartAccumulating(m_spCamera);
    m_root->Draw(m_spCamera);
    m_spAccumulator->FinishAccumulating();
    renderer->EndPaint();
    renderer->SetSorter(spSorter);
}

void FxWidgetManager::Update(float deltaTime) {
#ifdef PIRATES_MODERN
    // The sum in double, given to the widgets as float. The pause menu's widgets live the whole session and are
    // updated every drawn frame, and a float sum of frame times stops growing once a frame is under half its last
    // place: at 1000 frames a second after about nine hours (at 144 after 36), and it drifts long before. The
    // widgets' animations (the buttons' highlights) stood still from then on.
    m_timeSum += deltaTime;
    m_time = (float)m_timeSum;
#else
    m_time += deltaTime;
#endif
    m_root->Update(m_time, true);
    if (m_pBackdropEntity != NULL) {
        m_pBackdropEntity->Update(deltaTime);
        FEntity* entity = m_pBackdropEntity;
        if (entity->m_time >= (entity->m_pMesh != NULL ? entity->m_pMesh->m_animLength : 0.0f)) {
            entity->m_time = 0.0f;
        }
    }
}

// x, y are window pixels; the ray goes from the camera through the point of the 1024 x 768 interface they stretch
// to, so the test does not depend on the window's size or shape.
FxWidget* FxWidgetManager::HitTest(unsigned int x, unsigned int y) {
    FxWidget* found = NULL;
    NiPick pick;
    float pickX = ((float)x / (int)g_spRenderer->GetBackbufferWidth() - 0.5f) * FX_INTERFACE_WIDTH;
    float pickY = (1.0f - (float)y / (int)g_spRenderer->GetBackbufferHeight() - 0.5f) * FX_INTERFACE_HEIGHT;
    NiPoint3 origin = m_spCamera->GetWorldTranslate();
    pick.SetTarget(m_root);
    pick.SetIntersectType(NiPick::TRIANGLE_INTERSECT);
    pick.SetObserveAppCullFlag(true);
    NiPoint3 direction(pickX - origin.x, -origin.y, pickY - origin.z);
    pick.PickObjects(origin, direction, false);
    NiPick::Results& results = pick.GetResults();
    for (unsigned int i = 0; i < results.GetSize(); i++) {
        FxWidget* widget = NULL;
        for (NiAVObject* object = results.GetAt(i)->GetParent(); object != NULL; object = object->GetParent()) {
            if (NiIsKindOf(FxWidget, object)) {
                widget = static_cast<FxWidget*>(object);
                break;
            }
        }
        if (widget != NULL && widget->IsInScrollClip(x, y)) {
            found = widget;
            if (!widget->m_passThrough) {
                break;
            }
            found = NULL;
        }
    }
    return found;
}

void FxWidgetManager::SetFocus(FxWidget* widget) {
    FxWidget* registered;
    if (m_widgetsByName->GetAt(widget->GetName(), registered) && !widget->m_disabled && m_focus != widget) {
        if (m_focus != NULL) {
            m_focus->SetFocus(false);
        }
        m_focus = widget;
        widget->SetFocus(true);
    }
}

void FxWidgetManager::UpdateFocus(FxWidget* widget, unsigned int flags) {
    if (m_focus != NULL && m_focus->m_disabled) {
        m_focus = NULL;
    }
    if (widget != m_focus && (flags & FXM_LeftDown)) {
        if (m_focus != NULL) {
            m_focus->SetFocus(false);
        }
        if (widget == NULL || !widget->m_disabled) {
            m_focus = widget;
        }
        if (m_focus != NULL) {
            m_focus->SetFocus(true);
        }
    }
}

bool FxWidgetManager::OnMouse(unsigned int x, unsigned int y, unsigned int flags) {
    bool changed = false;
    FxWidget* widget = HitTest(x, y);
    if (m_hover != NULL && m_hover->m_pressed) {
        widget = m_hover;
    }
    if (widget != m_hover) {
        changed = true;
        if (m_hover != NULL) {
            m_hover->SetMouseOver(false);
        }
        m_hover = widget;
        if (widget != NULL) {
            widget->SetMouseOver(true);
        }
    }
    UpdateFocus(widget, flags);
    if (flags & FXM_LeftDown) {
        m_leftDown = widget;
    } else if (flags & FXM_MiddleDown) {
        m_middleDown = widget;
    } else if (flags & FXM_RightDown) {
        m_rightDown = widget;
    }
    if (m_focus != NULL && (flags & (FXM_Wheel | FXM_XDown))) {
        m_focus->OnMouse(x, y, flags);
        return widget != NULL;
    }
    if (flags & FXM_LeftUp) {
        if (m_leftDown != NULL) {
            SetFocus(m_leftDown);
            m_leftDown->OnMouse(x, y, flags);
            m_leftDown = NULL;
        }
        return widget != NULL;
    }
    if (flags & FXM_MiddleUp) {
        if (m_middleDown != NULL) {
            SetFocus(m_middleDown);
            m_middleDown->OnMouse(x, y, flags);
            m_middleDown = NULL;
        }
        return widget != NULL;
    }
    if (flags & FXM_RightUp) {
        if (m_rightDown != NULL) {
            SetFocus(m_rightDown);
            m_rightDown->OnMouse(x, y, flags);
            m_rightDown = NULL;
        }
        return widget != NULL;
    }
    if (widget != NULL && (!(flags & FXM_Move) || changed || m_hover->m_pressed)) {
        widget->OnMouse(x, y, flags);
    }
    return widget != NULL;
}
