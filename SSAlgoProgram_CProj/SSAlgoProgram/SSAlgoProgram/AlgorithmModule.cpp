#include "stdafx.h"
#include "AlgorithmModule.h"
#include <stdlib.h>
#include <fstream>
#include "ErrorCodeDefine.h"
#include "iMVS-6000PixelFormatDefine.h"


CAlgorithmModule::CAlgorithmModule()
{
	m_farea  = 1;
	m_fthred = 1;
}

CAlgorithmModule::~CAlgorithmModule()
{
}

int CAlgorithmModule::Init()
{

	int nRet = VM_M_GetModuleId(m_hModule, &m_nModuleId);
	if (IMVS_EC_OK != nRet)
	{
		m_nModuleId = -1;
		return nRet;
	}

	nRet = ResetDefaultParam();
	if (nRet != IMVS_EC_OK)
	{
		OutputDebugStringA("###Call ResetDefaultParam failed.");
	}

	return nRet;
}

/**
 * @brief  HKA_IMAGE 转 OpenCV cv::Mat
 * @param  hkaImage   输入的算法模块图像（灰度 HKA_IMG_MONO_08 / 彩色 HKA_IMG_RGB_RGB24_C3）
 * @return 转换后的 Mat；灰度返回 CV_8UC1，彩色返回 CV_8UC3（BGR 顺序）；失败返回空 Mat
 * @note   本函数只读 hkaImage，不修改、不释放 hkaImage.data[0]
 */
cv::Mat CAlgorithmModule::HKAImageToMat(const HKA_IMAGE& hkaImage)
{
	cv::Mat mat;

	// 1. 参数合法性检查
	if (NULL == hkaImage.data[0] || hkaImage.width <= 0 || hkaImage.height <= 0)
	{
		return mat;
	}

	// 2. 单通道灰度图：VM 的 MONO_08 与 OpenCV 的 CV_8UC1 内存排布一致，直接映射
	if (HKA_IMG_MONO_08 == hkaImage.format)
	{
		// 用 step[0] 作为行间距，兼容数据区带行对齐填充的情况
		cv::Mat wrap(hkaImage.height, hkaImage.width, CV_8UC1,
			hkaImage.data[0], (size_t)hkaImage.step[0]);
		mat = wrap.clone();   // 深拷贝，使 Mat 生命周期与共享内存解耦
	}
	// 3. 三通道彩色图：VM 为 RGB，OpenCV 为 BGR，需交换 R/B
	else if (HKA_IMG_RGB_RGB24_C3 == hkaImage.format)
	{
		cv::Mat wrap(hkaImage.height, hkaImage.width, CV_8UC3,
			hkaImage.data[0], (size_t)hkaImage.step[0]);
		cv::cvtColor(wrap, mat, cv::COLOR_RGB2BGR);
	}
	else
	{
		// 其他格式（如 MONO_10/12 等）本函数不支持
		return cv::Mat();
	}

	return mat;
}


/**
 * @brief  cv::Mat 转 HKA_IMAGE（调用前 dstImage.data[0] 必须已通过 AllocateSharedMemory 分配完成）
 * @param  srcMat     源 Mat：CV_8UC1（灰度）或 CV_8UC3（BGR 顺序）
 * @param  dstImage   目标 HKA_IMAGE；本函数只写 width/height/format/step 和像素，不申请、不释放内存
 * @return true 转换成功；false 参数非法或目标缓冲区未就绪
 * @note   dstImage.data[0] 指向共享内存时，严禁在本函数内 malloc/free，也不要对 dstImage 整体赋值
 *         为 {HKA_IMG_MONO_08, 0}，否则会把已申请好的 data[0] 指针清零（这是输出全黑图的常见原因）
 */
bool CAlgorithmModule::MatToHKAImage(const cv::Mat& srcMat, HKA_IMAGE& dstImage)
{
	// 1. 参数合法性检查
	if (srcMat.empty() || NULL == dstImage.data[0])
	{
		return false;
	}

	const int nChannels = srcMat.channels();
	if (1 != nChannels && 3 != nChannels)
	{
		return false;   // 不支持单通道、三通道以外的图像
	}

	// 2. 灰度图：Mat(CV_8UC1) -> HKA_IMG_MONO_08
	if (1 == nChannels)
	{
		dstImage.format = HKA_IMG_MONO_08;
		dstImage.width = srcMat.cols;
		dstImage.height = srcMat.rows;
		dstImage.step[0] = srcMat.cols;               // 行间距 = 单通道宽度

		char* pDst = (char*)dstImage.data[0];
		const size_t nRowBytes = (size_t)srcMat.cols;

		// 逐行拷贝：即使 Mat 不连续（ROI 裁剪、带 padding）也能正确写满
		for (int r = 0; r < srcMat.rows; ++r)
		{
			memcpy_s(pDst + r * nRowBytes, nRowBytes, srcMat.ptr(r), nRowBytes);
		}
	}
	// 3. 彩色图：Mat(CV_8UC3, BGR) -> HKA_IMG_RGB_RGB24_C3（RGB）
	else
	{
		cv::Mat rgbMat;
		cv::cvtColor(srcMat, rgbMat, cv::COLOR_BGR2RGB);   // 输出到局部变量，不改动调用者的 Mat

		dstImage.format = HKA_IMG_RGB_RGB24_C3;
		dstImage.width = rgbMat.cols;
		dstImage.height = rgbMat.rows;
		dstImage.step[0] = rgbMat.cols * 3;                // 行间距 = 3 × 单通道宽度

		char* pDst = (char*)dstImage.data[0];
		const size_t nRowBytes = (size_t)rgbMat.cols * 3;

		for (int r = 0; r < rgbMat.rows; ++r)
		{
			memcpy_s(pDst + r * nRowBytes, nRowBytes, rgbMat.ptr(r), nRowBytes);
		}
	}

	return true;
}



int CAlgorithmModule::GetInputImage(IN void* hInput, bool& bCamera, HKA_IMAGE* pInputImg)
{
	HKA_S32 nRet = IMVS_EC_UNKNOWN;
	HKA_S32 nImageStatus = 0;

	do
	{
		nRet = VmModule_GetInputImageByName(hInput,
			"InImage",
			"InImageWidth",
			"InImageHeight",
			"InImagePixelFormat",
			pInputImg,
			&nImageStatus);
		HKA_CHECK_BREAK(IMVS_EC_OK != nRet);
		bCamera = true;
	} while (0);

	return nRet;
}

bool CAlgorithmModule::GetMatImageFromhInput(IN const void* const hInput, char* strImage, char* strWidth, char* strHeight, char* strFormat, cv::Mat& dstMat)
{
	HKA_S32   nImageStatus = 0;
	HKA_IMAGE struInputImg;

	int nRet = VmModule_GetInputImageByName(hInput,
		strImage,              // 图像名
		strWidth,         // 图像宽度
		strHeight,        // 图像高度
		strFormat,   // 像素格式
		&struInputImg,
		&nImageStatus);
	if (IMVS_EC_OK != nRet)
	{
		return false;
	}
	// ---------- 2. HKA_IMAGE 转 Mat，调用 OpenCV 处理 ----------
	cv::Mat srcMat = HKAImageToMat(struInputImg);
	if (srcMat.empty())
	{
		return false;
	}
	srcMat.copyTo(dstMat);
	return true;
}
bool CAlgorithmModule::OutputMatImageTohOutput(IN void* hOutput, char* strImage, char* strWidth, char* strHeight, char* strFormat, cv::Mat& dstMat)
{
	// ---------- 3. 为输出图像申请共享内存，Mat 转 HKA_IMAGE ----------
	char* pSharedNameOut = NULL;
	HKA_IMAGE hkaOut;
	int nOutLen = dstMat.cols * dstMat.rows * dstMat.channels();
	int nRet = AllocateSharedMemory(m_nModuleId, nOutLen, (char**)(&hkaOut.data[0]), &pSharedNameOut);
	if (IMVS_EC_OK != nRet)
	{
		return false;
	}
	if (!MatToHKAImage(dstMat, hkaOut))        // 内部不再 malloc，仅写入像素
	{
		return false;
	}
	// ---------- 4. 输出图像与模块状态 ----------
	if (HKA_IMG_MONO_08 == hkaOut.format)
	{
		VmModule_OutputImageByName_8u_C1R(hOutput, 1, strImage, strWidth, strHeight,strFormat,&hkaOut, 0, pSharedNameOut);
	}
	else
	{
		VmModule_OutputImageByName_8u_C3R(hOutput, 1, strImage, strWidth, strHeight, strFormat,&hkaOut, 0, pSharedNameOut);
	}
	return true;
}

//
//形参	     类型						作用
//hInput	void*						模块输入参数集合的句柄，所有订阅进来的输入（含图像）都从这里按"参数名"读取
//hOutput	void*						模块输出参数集合的句柄，算法结果通过它按"输出参数名"写回，供下游模块订阅或在结果页显示
//modu_inpu MVDSDK_BASE_MODU_INPUT *    模块级输入数据结构，可直接在其中取到订阅的图像源等原始数据
int CAlgorithmModule::Process(IN void* hInput, IN void* hOutput, IN MVDSDK_BASE_MODU_INPUT* modu_input)
{
	std::cout << "CAlgorithmModule::Process -->begin" << endl;
	OutputDebugStringA("###Call CAlgorithmModule::Proces -->begin\n");
	int nErrCode = 0;

	//  VM 模块的参数可分为两类，获取方式不同：
	//	基本参数（输入输出参数）：输入参数一般通过订阅方式获取，用 VM_M_Getxxxx() 从 hInput 中读取。
	//	运行参数（算法参数）：即参数配置界面上用户设置的阈值、宽度等，通过 GetParam() 读取（详见第四节）。
	//	参数类型主要包括 整型 int、浮点型 float、字符串 string、二进制 byte、图像 image、点集 pointset 六种，每种都有对应的 Get / Set 接口。

	//接口参数含义：VM_M_GetFloat(输入句柄, 参数名, 数组索引, 输出值指针, 数组长度指针)。
	//第三个参数是数组下标——VM 的输入输出参数本质都是"数组"，单值参数取索引 0 即可。
	int nRet = IMVS_EC_OK;
	
	/*int nArrayCount = 0;
	int nRet = IMVS_EC_OK;*/

	//获取输入参数
	float inputData = 0;
	GetInputParamValue(hInput, "inputData", inputData);
	


	// 获取系统运行参数
	float area = 1;
	GetSystemRunParamValue("area", area);
	float thred = 1;
	GetSystemRunParamValue("thred", thred);

	//获取传入图像
	cv::Mat srcMat;
	GetMatImageFromhInput(
		hInput,
		"InImage",              // 图像名
		"InImageWidth",         // 图像宽度
		"InImageHeight",        // 图像高度
		"InImagePixelFormat",   // 像素格式
		srcMat
		);
	if(srcMat.empty())return IMVS_EC_OK;
	//设计图像算法
	cv::Mat grayImage;
	if(srcMat.channels() == 3) {
		cv::cvtColor(srcMat, grayImage, cv::COLOR_BGR2GRAY);
	}
	else
        grayImage = srcMat;



	cv::Mat mask = cv::Mat::zeros(grayImage.size(), CV_8UC1);
	cv::RotatedRect rrect;
	if (m_stBaseModuROIData.stRoiBox.size() > 0)
	{
		IMVS_ROI_BOX vmRect = m_stBaseModuROIData.stRoiBox[0].stRoiValue;
		rrect.angle = vmRect.fRoiAngle;
        rrect.center = cv::Point2f(vmRect.fRoiCenterX* m_stLastImageSize.nWidth, vmRect.fRoiCenterY* m_stLastImageSize.nHeight);
        rrect.size = cv::Size2f(vmRect.fRoiWidth* m_stLastImageSize.nWidth, vmRect.fRoiHeight* m_stLastImageSize.nHeight);
	}
	cv::Point2f pts[4];
	rrect.points(pts); // 四个浮点顶点

	//转成 int 顶点（fillPoly 要求 Point）
	std::vector<cv::Point> contour;
	for (int i = 0; i < 4; ++i)
	{
		contour.emplace_back(cvRound(pts[i].x), cvRound(pts[i].y));
	}
	// 填充多边形，白色为 ROI 区域
	cv::fillPoly(mask, std::vector<std::vector<cv::Point>>{contour}, cv::Scalar(255));
	cv::Rect rect = rrect.boundingRect();
	//判定Rect与原图的边界问题
    rect.x = std::max(rect.x, 0);
    rect.y = std::max(rect.y, 0);
    rect.width = std::min(rect.width, grayImage.cols - rect.x);
    rect.height = std::min(rect.height, grayImage.rows - rect.y);
	if(rect.width<=0||rect.height<=0) rect = cv::Rect(0,0, grayImage.cols, grayImage.rows);
	cv::Mat validImage;
    cv::bitwise_and(grayImage(rect), mask(rect), validImage);



	cv::Mat binImage = validImage > thred;

    cv::Mat kernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(3, 3));
    cv::morphologyEx(binImage, binImage, cv::MORPH_OPEN, kernel);

	std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
	cv::findContours(binImage, contours, hierarchy, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
	//设置输出参数
	float outputData =0;
	float maxArea = 0;
	cv::Rect detectRect;
	for (int i = 0; i < contours.size(); ++i)
    {
        double  s = cv::contourArea(contours[i]);
        if (s > maxArea)
        {
			maxArea = s;
			detectRect=cv::boundingRect(contours[i]);
        }
    }

	cv::Mat RGBValidImage;
    cv::cvtColor(binImage, RGBValidImage, cv::COLOR_GRAY2BGR);
	if (maxArea > area)
	{
		outputData = maxArea;
		cv::rectangle(RGBValidImage, detectRect, cv::Scalar(0, 255, 0), 2);
	}

	else outputData = 0;
	SetOutputParamValue(hOutput, "outputData", outputData);

	cv::Mat dstMat = RGBValidImage;


	//输出图像
	OutputMatImageTohOutput(
		hOutput, 
		"OutImage", 
		"OutImageWidth",
		"OutImageHeight", 
		"OutImagePixelFormat",
		dstMat
	);



	// 至此结束：hkaIn.data[0]、hkaOut.data[0] 均由 VM 框架管理，不要 free / delete
	//return nRet;

// 1.获取输入
	/************************************************/

	//ToDo Code...............

	/************************************************/

// 2.算法处理
	OutputDebugStringA("###Call CAlgorithmModule::Proces --> do algorighm process\n");

	/************************************************/

	//ToDo Code...............

	/************************************************/


// 3.输出结果
	
	/************************************************/

	//ToDo Code...............

	/************************************************/

	if (nErrCode != IMVS_EC_OK)
	{
		return IMVS_EC_PARAM;
	}

	/************************************************/
	//默认算法时间20ms，根据实际时间计算
	MODULE_RUNTIME_INFO struRunInfo = { 0 };
	struRunInfo.fAlgorithmTime = 20;
	VM_M_SetModuleRuntimeInfo(m_hModule, &struRunInfo);

	OutputDebugStringA("###Call CAlgorithmModule::Proces end\n");

	return IMVS_EC_OK;
}


int CAlgorithmModule::GetParam(IN const char* szParamName, OUT char* pBuff, IN int nBuffSize, OUT int* pDataLen)
{
	OutputDebugStringA("###Call CAlgorithmModule::GetParam");

	int nMsgLen = 0;
	int nErrCode = IMVS_EC_OK;
	if (szParamName == NULL || strlen(szParamName) == 0 || pBuff == NULL || nBuffSize <= 0 || pDataLen == NULL)
	{
		return IMVS_EC_PARAM;
	}
 	//memset(pBuff, 0, nBuffSize);
	
	if (0 == strcmp("thred", szParamName))
	{
		sprintf_s(pBuff, nBuffSize, "%f", m_fthred);
	}
	else if (0 == strcmp("area", szParamName))
	{
		sprintf_s(pBuff, nBuffSize, "%f", m_farea);
	}
	else
	{
		return CVmAlgModuleBase::GetParam(szParamName, pBuff, nBuffSize, pDataLen);
	}
	//if(0 == strcmp(szParamName, "paramA"))
	//{
	//	  sprintf(pBuff, nBuffSize, "", ..);
	//}
	
	return nErrCode;
}

int CAlgorithmModule::SetParam(IN const char* szParamName, IN const char* pData, IN int nDataLen)
{
	OutputDebugStringA("###Call CAlgorithmModule::SetParam");

	int nErrCode = IMVS_EC_OK;
	if (szParamName == NULL || strlen(szParamName) == 0 || pData == NULL || nDataLen == 0)
	{
		return IMVS_EC_PARAM;
	}

	if (0 == strcmp("thred", szParamName))
	{
		sscanf_s(pData, "%f", &m_fthred);
	}
	else if (0 == strcmp("area", szParamName))
	{
		sscanf_s(pData, "%f", &m_farea);
	}
	else
	{
		return CVmAlgModuleBase::SetParam(szParamName, pData, nDataLen);
	}

	return nErrCode;
}


/////////////////////////////模块须导出的接口（实现开始）//////////////////////////////////////////

LINEMODULE_API CAbstractUserModule* __stdcall CreateModule(void* hModule)
{
	assert(hModule != NULL);
   

	// 创建用户模块，并记录实例。
	CAlgorithmModule* pUserModule = new(nothrow) CAlgorithmModule;

	if (pUserModule == NULL)
	{
		return NULL;
	}

	pUserModule->m_hModule = hModule;

	int nRet = pUserModule->Init();
	if (IMVS_EC_OK != nRet)
	{
		delete pUserModule;
		return NULL;
	}

	OutputDebugStringA("###Call CreateModule");

	return pUserModule;
}


LINEMODULE_API void __stdcall DestroyModule(void* hModule, CAbstractUserModule* pUserModule)
{
	assert(hModule != NULL);
	OutputDebugStringA("###Call DestroyModule");

	if (pUserModule != NULL)
	{
		delete pUserModule;
	}
}
/////////////////////////////模块须导出的接口（实现结束）//////////////////////////////////////////
