pipeline {
  agent {
    node {
      label 'Linux'
    }

  }
  stages {
    stage('Checkout') {
      steps {
        git(url: 'https://github.com/rohmer/PanelForge-Studio', branch: 'Dev', poll: true)
      }
    }
    stage('error') {
      steps {
        cmake(installation: 'LinuxCMake', workingDir: 'built')
      }
    }
  }
}
