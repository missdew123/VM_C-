#ifdef EXAMPLEMODULE_EXPORTS
#define LINEMODULE_API __declspec(dllexport)
#else
#define LINEMODULE_API __declspec(dllimport)
#endif
#include "VmModuleBase.h"
#include "VmAlgModuBase.h"
#include "ErrorCodeDefine.h"
#include "VmModuleSharedMemoryBase.h"
#include "opencv2/opencv.hpp"


// This class is exported from the LineModule.dll
class LINEMODULE_API CAlgorithmModule : public CVmAlgModuleBase, public CModuleSharedMemoryBase
{
public:
	// 构造函数
	explicit CAlgorithmModule();

	// 析构函数
	virtual ~CAlgorithmModule();

public:

	// 初始化
	int Init();

	// 处理算法
	int Process(IN void* hInput, IN void* hOutput, IN MVDSDK_BASE_MODU_INPUT* modu_input);

	// 获取算法参数
	int GetParam(IN const char* szParamName, OUT char* pBuff, IN int nBuffSize, OUT int* pDataLen);

	// 设置算法参数
	int SetParam(IN const char* szParamName, IN const char* pData, IN int nDataLen);

public:
	bool GetMatImageFromhInput(
		IN const void* const hInput,
		char* strImage,
		char* strWidth,
		char* strHeight,
		char* strFormat, 
		cv::Mat& dstMat);
	bool OutputMatImageTohOutput(
		IN void* hOutput,
		char* strImage,
		char* strWidth,
		char* strHeight,
		char* strFormat, 
		cv::Mat& dstMat);
	template <typename T>
	bool  GetSystemRunParamValue(const char* paramName_, T& value_);
	template <typename T>
	bool GetInputParamValue(IN const void* hInput_, IN const char* paramName_, T& value_);
	template <typename T>
	bool SetOutputParamValue(IN const void* hOutput_, IN const char* paramName_, T& value_);
private:
	bool MatToHKAImage(const cv::Mat& srcMat, HKA_IMAGE& dstImage);
	cv::Mat HKAImageToMat(const HKA_IMAGE& hkaImage);
	int GetInputImage(IN void* hInput, bool& bCamera, HKA_IMAGE* pInputImg);

public:
	//void* m_hModule;   // 模块句柄 - 4.3 在基类中定义

private:
	//char* m_pShareBuf = nullptr;   // 本进程映射视图，可直接写
	//char* m_pShareName = nullptr;   // SDK 返回的名字，下游靠它 attach
	//size_t m_nShareCap = 0;         // 已申请的字节容量（不是当前帧要用的长度）

private:

	float m_fthred;
	float m_farea;

};
// 获取输入参数
template <typename T>
bool  CAlgorithmModule::GetSystemRunParamValue(const char* paramName_, T& value_)
{
	// ---- 系统配置的运行参数 ----
	char pBuff[1024] = { 0 };
	int  pDataLen = sizeof(pBuff);
	if (GetParam(paramName_, pBuff, sizeof(pBuff), &pDataLen) == IMVS_EC_OK)
	{
		value_ = atoi(pBuff);          // 字符串转整型
		return true;
	}
	else
		return false;
}
template <typename T>
bool CAlgorithmModule::GetInputParamValue(IN const void* hInput_, IN const char* paramName_, T& value_)
{
	int nArrayCount = 0;
	if (VM_M_GetFloat(hInput_, paramName_, 0, &value_, &nArrayCount) == IMVS_EC_OK) return true;
	else return false;
}
template <typename T>
bool CAlgorithmModule::SetOutputParamValue(IN const void* hOutput_, IN const char* paramName_, T& value_)
{
	if (VM_M_SetFloat(hOutput_, paramName_, 0, value_) == IMVS_EC_OK) return true;
	else return false;
}

/////////////////////////////模块与主程序的接口，实现开始//////////////////////////////////////////
#ifdef __cplusplus
extern "C"
{
#endif

	// 使用 __stdcall 调用约定，请在 .def 文件中添加接口函数
	LINEMODULE_API CAbstractUserModule* __stdcall CreateModule(void* hModule);
	LINEMODULE_API void __stdcall DestroyModule(void* hModule, CAbstractUserModule* pUserModule);

#ifdef __cplusplus
};
#endif
/////////////////////////////模块与主程序的接口，实现结束//////////////////////////////////////////