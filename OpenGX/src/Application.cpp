#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <iostream>


#include "Renderer.h"

#include "IndexBuffer.h"
#include "VertexBuffer.h"
#include "VertexArray.h"
#include "VertexBufferLayout.h"
#include "Shader.h"
#include "Texture.h"

#include "glm/glm.hpp"
#include "glm/gtc/matrix_transform.hpp"

#include "imgui/imgui.h"
#include "imgui/imgui_impl_glfw.h"
#include "imgui/imgui_impl_opengl3.h"


// Taşınabilir COUNT makrosu
#ifdef _MSC_VER
	// MSVC: Derleyicinin güvenli versiyonunu kullan
#define COUNT(x) _countof(x)
#define ASSERT(x) if(!(x)) __debugbreak();
#define GlCall(x) GLClearError();\
	x;\
	ASSERT(GLLogCall(#x,__FILE__,__LINE__))
#else
	// Diğer derleyiciler (GCC, Clang, MinGW): Standart yöntem
#define COUNT(x) (sizeof(x) / sizeof((x)[0]))
//#define ASSERT(x) if(!(x)) __debugbreak();
#endif



static void GLClearError()
{
	while (glGetError() != GL_NO_ERROR);
}

static bool GLLogCall()
{
	while (GLenum error = glGetError())
	{
		std::cerr << "[OpenGL Error] (" << error << ")" << std::endl;
		return false;
	}
	return true;
}

static bool GLLogCall(const char* function, const char* file, int line)
{
	while (GLenum error = glGetError())
	{
		std::cerr << "[OpenGL Error] (" << error << "): " << function <<
			" " << file << ":" << line << std::endl;
		return false;
	}
	return true;
}




int main(void)
{
	GLFWwindow* window;

	/* Initialize the library */
	if (!glfwInit())
		return -1;

	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 4);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_COMPAT_PROFILE);

	GLFWmonitor* monitor = glfwGetPrimaryMonitor();
	const GLFWvidmode* mode = glfwGetVideoMode(monitor);

	int windowWidth = 960;
	int windowHeight = 540;

	int posX = (mode->width - windowWidth) / 2;
	int posY = (mode->height - windowHeight) / 2;
	// Create window with graphics context
	float main_scale = ImGui_ImplGlfw_GetContentScaleForMonitor(glfwGetPrimaryMonitor()); // Valid on GLFW 3.3+ only
	/* Create a windowed mode window and its OpenGL context */
	window = glfwCreateWindow(windowWidth, windowHeight, "Hello World", NULL, NULL);

	if (!window)
	{
		glfwTerminate();
		return -1;
	}

	glfwSetWindowPos(window, posX, posY);

	/* Make the window's context current */
	glfwMakeContextCurrent(window);
	glfwSwapInterval(1); // Enable vsync


	GLenum err = glewInit();
	if (GLEW_OK != err)
	{
		/* Problem: glewInit failed, something is seriously wrong. */
		std::cerr << "Error: " << glewGetErrorString(err) << std::endl;

	}
	std::cout << "Status: Using GLEW " << glewGetString(GLEW_VERSION) << std::endl;

	if (glewIsSupported("GL_VERSION_4_4"))
	{
		std::cout << "Ready for OpenGL 4.4" << std::endl;
	}

	//•	Context oluşturduktan sonra glGetString(GL_RENDERER) ve GL_VERSION yazdırın. Eğer "GDI Generic", "Microsoft Remote Display" veya "llvmpipe" görürseniz donanım hızlandırma yok/yerine yazılım kullanılıyor.
	{
	float positions[] = {
		100.0f,100.0f, 0.0f, 0.0f,
		200.0f,100.0f, 1.0f, 0.0f,
		200.0f,200.0f, 1.0f, 1.0f,
		100.0f,200.0f, 0.0f, 1.0f,
	};

	unsigned int indices[] = {
		0, 1, 2,
		2, 3, 0 };

	GlCall(glEnable(GL_BLEND));//render classında da tanımlanabilir. bende şeffaflık sorunu olmadı ama bazı durumlarda bu gerekli olabilir.
	GlCall(glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));//render classında da tanımlanabilir

	VertexArray va;
	VertexBuffer vb(positions, sizeof(positions));
	
	VertexBufferLayout layout;//bir binary blob oluşturuyoruz ve içine vertex bufferdaki verilerin nasıl düzenlendiğini tanımlıyoruz
	layout.Push<float>(2);//köşe vektör x ve y koordinatları 3f olsaydı biz 2f kullandık çünkü 2d çiziyoruz
	layout.Push<float>(2);//texture koordinatları u ve v
	va.AddBuffer(vb,layout);
	//va.Bind();

	
	IndexBuffer ib(indices, 6);

	glm::mat4 proj = glm::ortho(0.0f, 960.0f, 0.0f, 540.0f, -1.0f, 1.0f);
	glm::mat4 view = glm::translate(glm::mat4(1.0f), glm::vec3(-100.0f, 0.0f, 0.0f));
	glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(200.0f, 200.0f, 0.0f));

	glm::mat4 mvp = proj * view * model;
	
	Shader shader("res/shaders/Basic.shader");
	shader.Bind();
	//shader.SetUniform4f("u_Color", 0.2f, 0.3f, 0.8f, 1.0f);	
	shader.SetUniformMat4f("u_MVP", mvp);
	
	Texture texture("res/textures/OpenGL_logo.png");
	texture.Bind();
	shader.SetUniform1i("u_Texture", 0);
	
	
	
	va.Unbind();
	vb.Unbind();
	ib.Unbind();
	shader.Unbind();

	Renderer renderer;
	// Setup Dear ImGui context
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();
	ImGuiIO& io = ImGui::GetIO(); (void)io;
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;     // Enable Keyboard Controls
	io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;      // Enable Gamepad Controls


	// Setup Dear ImGui style
	ImGui::StyleColorsDark();

	// Setup scaling
	ImGuiStyle& style = ImGui::GetStyle();
	style.ScaleAllSizes(main_scale);        // Bake a fixed style scale. (until we have a solution for dynamic style scaling, changing this requires resetting Style + calling this again)
	style.FontScaleDpi = main_scale;        // Set initial font scale. (in docking branch: using io.ConfigDpiScaleFonts=true automatically overrides this for every window depending on the current monitor)

	// Setup Platform/Renderer backends
	ImGui_ImplGlfw_InitForOpenGL(window, true);
	// Initialize OpenGL3 renderer backend (required)
	ImGui_ImplOpenGL3_Init("#version 130");

	float r = 0.0f;
	float increment = 0.05f;

	bool show_demo_window = true;
	bool show_another_window = false;
	ImVec4 clear_color = ImVec4(0.45f, 0.55f, 0.60f, 1.00f);
	/* Loop until the user closes the window */
	while (!glfwWindowShouldClose(window))
	{
		/* Render here */
		renderer.Clear();
		// Start the Dear ImGui frame
		ImGui_ImplOpenGL3_NewFrame();
		ImGui_ImplGlfw_NewFrame();
		ImGui::NewFrame();


		shader.Bind();
		//shader.SetUniform4f("u_Color", r, 0.3f, 0.8f, 1.0f);	
		va.Bind();
		ib.Bind();

		renderer.Draw(va, ib, shader);


		if (r > 1.0f)
			increment = -0.005f;
		else if (r < 0.0f)
			increment = 0.005f;

		r += increment;



		{
			static float f = 0.0f;
			static int counter = 0;

			ImGui::Begin("Hello, world!");                          // Create a window called "Hello, world!" and append into it.

			ImGui::Text("This is some useful text.");               // Display some text (you can use a format strings too)
			ImGui::Checkbox("Demo Window", &show_demo_window);      // Edit bools storing our window open/close state
			ImGui::Checkbox("Another Window", &show_another_window);

			ImGui::SliderFloat("float", &f, 0.0f, 1.0f);            // Edit 1 float using a slider from 0.0f to 1.0f
			ImGui::ColorEdit3("clear color", (float*)&clear_color); // Edit 3 floats representing a color

			if (ImGui::Button("Button"))                            // Buttons return true when clicked (most widgets return true when edited/activated)
				counter++;
			ImGui::SameLine();
			ImGui::Text("counter = %d", counter);

			//ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / io.Framerate, io.Framerate);
			ImGui::End();
		}



		// Rendering
		ImGui::Render();
		ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());


		/* Swap front and back buffers */
		GlCall(glfwSwapBuffers(window));

		/* Poll for and process events */
		GlCall(glfwPollEvents());
	}
	}
	// Cleanup
	ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplGlfw_Shutdown();
	ImGui::DestroyContext();
	glfwTerminate();
	
	return 0;
}