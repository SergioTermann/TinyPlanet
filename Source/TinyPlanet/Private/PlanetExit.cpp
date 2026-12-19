#include "PlanetExit.h"
#include "CoreMinimal.h"
#include "Misc/OutputDeviceRedirector.h"

#if PLATFORM_IOS
#import <UIKit/UIKit.h>
#include <objc/message.h>
#include <unistd.h>
#endif

bool PlanetExit::LeaveNow()
{
#if PLATFORM_IOS
	UE_LOG(LogTemp, Log, TEXT("TinyPlanet: leaving to the home screen"));
	if (GLog) GLog->Flush();
	dispatch_async(dispatch_get_main_queue(), ^
	{
		// Like pressing the home button: the app slides away to the home screen
		UIApplication* App = [UIApplication sharedApplication];
		SEL Suspend = NSSelectorFromString(@"suspend");
		if ([App respondsToSelector:Suspend])
		{
			((void (*)(id, SEL))objc_msgSend)(App, Suspend);
		}
		// ...then, once it is out of sight, the process ends (no engine shutdown: that is what used to hang)
		dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.7 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^
		{
			_exit(0);
		});
	});
	return true;
#else
	return false;
#endif
}
