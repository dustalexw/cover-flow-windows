// projectM on Windows calls OpenGL through GLEW, which the app must initialise once a
// context is current. Kept apart from Qt's OpenGL headers: glew.h must come first.
#include <GL/glew.h>

bool coverflowInitGlew() {
    glewExperimental = GL_TRUE;      // core profiles need this for GLEW to load everything
    const GLenum result = glewInit();
    glGetError();                    // glewInit leaves GL_INVALID_ENUM behind on core profiles
    return result == GLEW_OK;
}
