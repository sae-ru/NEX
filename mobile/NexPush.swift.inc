
extension AppDelegate: UNUserNotificationCenterDelegate {
    func application(_ app: UIApplication,didRegisterForRemoteNotificationsWithDeviceToken token:Data) {
        NexDevice.pushReply?(token.map { String(format:"%02x",$0) }.joined())
    }
    func application(_ app: UIApplication,didFailToRegisterForRemoteNotificationsWithError error:Error) {
        NexDevice.pushReply?(nil)
    }
    func userNotificationCenter(_ center:UNUserNotificationCenter,willPresent notification:UNNotification,
                                withCompletionHandler completion:@escaping (UNNotificationPresentationOptions)->Void) {
        storePush(notification)
        completion([.banner,.sound])
    }
    func userNotificationCenter(_ center:UNUserNotificationCenter,didReceive response:UNNotificationResponse,
                                withCompletionHandler completion:@escaping ()->Void) {
        storePush(response.notification)
        completion()
    }
    private func storePush(_ notification:UNNotification) {
        guard notification.request.trigger is UNPushNotificationTrigger else { return }
        let content = notification.request.content
        UserDefaults.standard.set(["title":content.title,"body":content.body],forKey:"nex.push")
    }
}
