#ifndef APP_RESOURCES_H
#define APP_RESOURCES_H

// What an app uses besides its runtime. An app may end without switching it off, by the back button or an error.
class AppResources {
public:
    static void release();
};

#endif // APP_RESOURCES_H
