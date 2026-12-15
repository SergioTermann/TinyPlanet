// iOS 27 refuses to launch apps that have not adopted the UIScene lifecycle, and UE 5.6's
// IOSAppDelegate still creates a bare UIWindow in didFinishLaunching. This scene delegate
// (named in Info.plist via AdditionalPlistData in DefaultEngine.ini) attaches that window to
// the scene UIKit creates, and forwards the scene's foreground/background events to the
// engine's app delegate, which no longer receives them once scenes are adopted.

#if PLATFORM_IOS && !PLATFORM_TVOS && !PLATFORM_VISIONOS

#include "CoreMinimal.h"
#include "IOS/IOSAppDelegate.h"
#include "IOS/IOSView.h"
#import <UIKit/UIKit.h>

@interface TPSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (strong, nonatomic) UIWindow* window;
@end

@implementation TPSceneDelegate

- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)connectionOptions
{
	if (![scene isKindOfClass:[UIWindowScene class]])
	{
		return;
	}
	UIWindowScene* WindowScene = (UIWindowScene*)scene;
	IOSAppDelegate* App = [IOSAppDelegate GetDelegate];
	UIWindow* Window = App.Window;
	if (Window == nil)
	{
		Window = [[UIWindow alloc] initWithWindowScene:WindowScene];
		App.Window = Window;
	}
	else
	{
		Window.windowScene = WindowScene;
		Window.frame = WindowScene.coordinateSpace.bounds;
	}
	self.window = Window;
	[Window makeKeyAndVisible];
	App.InterfaceOrientation = WindowScene.interfaceOrientation;

	// UE sizes its root and game views from [UIScreen mainScreen].bounds, which under the scene
	// lifecycle can still be portrait while the scene is landscape. The game view then covers only
	// part of the screen, and touches outside it are lost. Keep every level matched to the scene;
	// FIOSView::layoutSubviews then pushes the new size through to the renderer.
	[self FitViews];
	[NSTimer scheduledTimerWithTimeInterval:0.25 target:self selector:@selector(FitViews) userInfo:nil repeats:YES];
}

static void TPFit(UIView* View, CGRect Rect)
{
	if (View != nil && !CGRectEqualToRect(View.frame, Rect))
	{
		NSLog(@"[TinyPlanet] resize %@ %@ -> %@", NSStringFromClass([View class]), NSStringFromCGRect(View.frame), NSStringFromCGRect(Rect));
		View.frame = Rect;
		[View setNeedsLayout];
	}
}

- (void)FitViews
{
	UIWindow* Window = self.window;
	UIWindowScene* WindowScene = Window.windowScene;
	if (WindowScene == nil)
	{
		return;
	}
	IOSAppDelegate* App = [IOSAppDelegate GetDelegate];
	TPFit(Window, WindowScene.coordinateSpace.bounds);
	UIView* Root = App.RootView;
	if (Root != nil && Root.superview != nil)
	{
		// On iOS 27 the root view sits inside a system container (UIDropShadowView) that is pushed
		// down by the top safe-area inset; place the root view so it covers the window exactly.
		TPFit(Root, [Root.superview convertRect:Window.bounds fromView:Window]);
	}
	FIOSView* Game = App.IOSView;
	if (Game != nil && Game.superview != nil && !CGRectEqualToRect(Game.frame, Game.superview.bounds))
	{
		TPFit(Game, Game.superview.bounds);
		// same as FIOSWindow::OnConsoleResolutionChanged: refresh ViewSize (used to scale touches)
		// before the layout pass resizes the backbuffer
		const CGRect Frame = Game.frame;
		[Game CalculateContentScaleFactor:(int)Frame.size.width ScreenHeight:(int)Frame.size.height];
	}

	// Diagnostics for the view geometry (TinyPlanet.log): a few samples at start-up, then rarely
	static int32 Ticks = 0;
	if (Game != nil && (Ticks < 40 ? (Ticks % 4) == 0 : (Ticks % 120) == 0))
	{
		const CAMetalLayer* Layer = (CAMetalLayer*)Game.layer;
		auto R = [](CGRect Rc) { return FString::Printf(TEXT("(%.0f,%.0f %.0fx%.0f)"), Rc.origin.x, Rc.origin.y, Rc.size.width, Rc.size.height); };
		const UIEdgeInsets Safe = Window.safeAreaInsets;
		UE_LOG(LogTemp, Log, TEXT("[TPScene] t=%d screen=%s scene=%s window=%s root-in-window=%s(super %s) game=%s(super %s) layer=%s drawable=%.0fx%.0f csf=%.2f viewsize=%.0fx%.0f safe=%.0f,%.0f,%.0f,%.0f orient=%d"),
			Ticks, *R([UIScreen mainScreen].bounds), *R(WindowScene.coordinateSpace.bounds), *R(Window.frame),
			*R([Root convertRect:Root.bounds toView:Window]), Root.superview == Window ? TEXT("window") : *FString(NSStringFromClass([Root.superview class])),
			*R(Game.frame), Game.superview == Root ? TEXT("root") : *FString(NSStringFromClass([Game.superview class])),
			*R(Layer.frame), Layer.drawableSize.width, Layer.drawableSize.height, Game.contentScaleFactor,
			Game.ViewSize.width, Game.ViewSize.height, Safe.top, Safe.left, Safe.bottom, Safe.right, (int)WindowScene.interfaceOrientation);
	}
	if (Game != nil) ++Ticks;
}

- (void)sceneWillResignActive:(UIScene*)scene
{
	[[IOSAppDelegate GetDelegate] applicationWillResignActive:[UIApplication sharedApplication]];
}

- (void)sceneDidEnterBackground:(UIScene*)scene
{
	[[IOSAppDelegate GetDelegate] applicationDidEnterBackground:[UIApplication sharedApplication]];
}

- (void)sceneWillEnterForeground:(UIScene*)scene
{
	[[IOSAppDelegate GetDelegate] applicationWillEnterForeground:[UIApplication sharedApplication]];
}

- (void)sceneDidBecomeActive:(UIScene*)scene
{
	[[IOSAppDelegate GetDelegate] applicationDidBecomeActive:[UIApplication sharedApplication]];
}

@end

// Keeps the linker from dropping the class: nothing else references it by symbol.
struct FTPSceneDelegateAnchor
{
	FTPSceneDelegateAnchor() { (void)[TPSceneDelegate class]; }
};
static FTPSceneDelegateAnchor GTPSceneDelegateAnchor;

#endif
